/*
 * puente: lleva GNOME (mutter sin pantalla, Wayland) a la app de Android.
 *  - Pide a mutter la captura (ScreenCast) del monitor virtual. Con nuestro mutter (UBUNTU_MOVIL_BUFERES) la app le
 *    manda la entrada directo (mutter-entrada-app.patch) y basta la captura; si no, una sesión de escritorio remoto
 *    (RemoteDesktop + ScreenCast enlazadas) para inyectar la entrada.
 *  - Recibe los cuadros por PipeWire. Sin copias (mutter con mutter-buferes-app.patch): son dma-bufs de
 *    AHardwareBuffers de la app y solo se le dice cuál mostrar (por el inodo). Si no, memfd: el descriptor viaja
 *    una vez por SCM_RIGHTS y después solo el número de búfer. Mientras la app lee un cuadro, el búfer no se le
 *    devuelve a PipeWire; si llegan más, se queda solo con el más nuevo.
 *  - Sin nuestro mutter, recibe de la app toques, teclas y puntero, y los inyecta con la API RemoteDesktop.
 *
 * Compilar dentro de Ubuntu:
 *   gcc -O2 -o puente puente.c $(pkg-config --cflags --libs libpipewire-0.3 gio-unix-2.0)
 * Uso: puente   (con DBUS_SESSION_BUS_ADDRESS de la sesión de gnome-shell)
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>
#include <spa/param/buffers.h>
#include "vista.h"

static GDBusConnection *bus;
static char *sesion_rd, *sesion_sc, *flujo; /* rutas D-Bus: escritorio remoto (sin entrada directa), captura, flujo */
static struct pw_main_loop *pw_bucle;
static struct pw_stream *pw_flujo;
static struct spa_video_info_raw formato;
static int servidor = -1, cliente = -1;
static guint fuente_cliente;                 /* vigilancia del socket de la app en el bucle */
/* Búferes que tiene la app (ver vista.h) y el más nuevo en espera. Con dos, a 120 Hz se perdían cuadros: el de
 * pantalla vuelve recién cuando sale el siguiente, un refresco después de que SurfaceFlinger lo toma. */
#define EN_APP_MAX 3
static struct pw_buffer *en_app[EN_APP_MAX], *pendiente;
static gboolean iniciada;                    /* la sesión arranca con la primera app: mutter le pide los búferes */
static uint32_t generacion = 1, app_actual = 1;  /* ids de búfer y número de conexión de la app */
static gint64 marca_toque;                   /* µs (CLOCK_MONOTONIC) del último toque inicial sin cuadro todavía */

/* Datos por búfer de PipeWire (b->user_data). */
struct mio { uint32_t id, enviado_a; }; /* enviado_a: conexión de la app que ya tiene su descriptor */

static GVariant *llama(const char *ruta, const char *iface, const char *metodo, GVariant *args, const char *tipo) {
    GError *e = NULL;
    const char *nombre = g_str_has_prefix(iface, "org.gnome.Mutter.ScreenCast") ? "org.gnome.Mutter.ScreenCast"
                                                                               : "org.gnome.Mutter.RemoteDesktop";
    GVariant *r = g_dbus_connection_call_sync(bus, nombre, ruta, iface, metodo, args,
                                              tipo ? G_VARIANT_TYPE(tipo) : NULL, 0, -1, NULL, &e);
    if (!r) { fprintf(stderr, "puente: %s.%s: %s\n", iface, metodo, e->message); exit(1); }
    return r;
}

/* Entrada: llamadas sin esperar respuesta (no frenan el bucle). */
static void inyecta(const char *metodo, GVariant *args) {
    if (!sesion_rd) return; /* entrada directa: la app se la manda a mutter */
    g_dbus_connection_call(bus, "org.gnome.Mutter.RemoteDesktop", sesion_rd, "org.gnome.Mutter.RemoteDesktop.Session",
                           metodo, args, NULL, G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL, NULL);
}

/* ---------- cuadros hacia la app ---------- */
static void devuelve(struct pw_buffer *b) { if (b) pw_stream_queue_buffer(pw_flujo, b); }

static int libre_en_app(void) {
    for (int i = 0; i < EN_APP_MAX; i++) if (!en_app[i]) return i;
    return -1;
}

static void manda(struct pw_buffer *b) {
    struct mio *m = b->user_data;
    struct spa_data *d = &b->buffer->datas[0];
    int dma = d->type == SPA_DATA_DmaBuf;
    struct stat st = {0};
    if (dma) fstat(d->fd, &st); /* la app reconoce su AHardwareBuffer por el inodo del dma-buf */
    struct vista_cuadro c = {
        .id = m->id, .ancho = formato.size.width, .alto = formato.size.height, .paso = d->chunk->stride,
        .desde = d->mapoffset + d->chunk->offset, .tam_mapa = d->mapoffset + d->maxsize,
        .con_fd = !dma && m->enviado_a != app_actual,
        .formato = formato.format == SPA_VIDEO_FORMAT_BGRA ? VISTA_BGRA : VISTA_BGRX, .inodo = st.st_ino,
    };
    struct iovec io = { &c, sizeof c };
    char ctl[CMSG_SPACE(sizeof(int))] = {0};
    struct msghdr msg = { .msg_iov = &io, .msg_iovlen = 1 };
    if (c.con_fd) {
        msg.msg_control = ctl; msg.msg_controllen = sizeof ctl;
        struct cmsghdr *h = CMSG_FIRSTHDR(&msg);
        h->cmsg_level = SOL_SOCKET; h->cmsg_type = SCM_RIGHTS; h->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(h), &d->fd, sizeof(int));
    }
    if (sendmsg(cliente, &msg, MSG_NOSIGNAL) < 0) { perror("puente: sendmsg"); devuelve(b); return; } /* la app se fue: lo maneja lee_app */
    m->enviado_a = app_actual; en_app[libre_en_app()] = b;
}

static void al_procesar(void *datos) {
    struct pw_buffer *b = pw_stream_dequeue_buffer(pw_flujo);
    if (!b) return;
    struct spa_data *d = &b->buffer->datas[0];
    /* sin píxeles (solo metadatos del cursor) o en otro tipo de memoria: se devuelve */
    static int visto; if (!visto++) fprintf(stderr, "puente: primer búfer tipo %u tamaño %u\n", d->type, d->chunk->size);
    if ((d->type != SPA_DATA_MemFd && d->type != SPA_DATA_DmaBuf) || !d->chunk->size) { devuelve(b); return; }
    /* latencia: del toque que llegó de la app al primer cuadro que da PipeWire (la app mide el resto, ver vista.c) */
    if (marca_toque) {
        gint64 t = g_get_monotonic_time() - marca_toque;
        struct spa_meta_header *h = spa_buffer_find_meta_data(b->buffer, SPA_META_Header, sizeof *h);
        if (t < 500000) fprintf(stderr, "puente: latencia toque→cuadro de PipeWire %.1f ms (fecha de mutter %+.1f ms)\n", t / 1e3,
                                h ? (h->pts / 1000 - marca_toque) / 1e3 : 0.0);
        marca_toque = 0;
    }
    /* sin app o con la app llena se guarda el más nuevo: mutter solo manda cuadros cuando algo cambia */
    if (cliente < 0 || libre_en_app() < 0) { devuelve(pendiente); pendiente = b; return; }
    manda(b);
}

static void al_agregar(void *datos, struct pw_buffer *b) {
    struct mio *m = g_new0(struct mio, 1); m->id = generacion++; b->user_data = m;
}
static void al_quitar(void *datos, struct pw_buffer *b) {
    for (int i = 0; i < EN_APP_MAX; i++) if (en_app[i] == b) en_app[i] = NULL;
    if (pendiente == b) pendiente = NULL;
    g_free(b->user_data);
}

static void al_cambiar_param(void *datos, uint32_t id, const struct spa_pod *param) {
    if (id != SPA_PARAM_Format || !param) return;
    /* Con dma-buf mutter primero ofrece el modificador sin fijar y luego lo fija (ver vista.h): esperar. */
    const struct spa_pod_prop *mod = spa_pod_find_prop(param, NULL, SPA_FORMAT_VIDEO_modifier);
    if (mod && (mod->flags & SPA_POD_PROP_FLAG_DONT_FIXATE)) return;
    spa_format_video_raw_parse(param, &formato);
    fprintf(stderr, "puente: formato %ux%u (%u) %s\n", formato.size.width, formato.size.height, formato.format,
            mod ? "dma-buf (sin copias)" : "memfd (con copia)");
    uint8_t mem[256]; struct spa_pod_builder pb = SPA_POD_BUILDER_INIT(mem, sizeof mem);
    const struct spa_pod *p = spa_pod_builder_add_object(&pb, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers,
        SPA_PARAM_BUFFERS_dataType, SPA_POD_CHOICE_FLAGS_Int(1 << (mod ? SPA_DATA_DmaBuf : SPA_DATA_MemFd)));
    const struct spa_pod *ps[2] = { p, spa_pod_builder_add_object(&pb, SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta, /* fecha de mutter */
        SPA_PARAM_META_type, SPA_POD_Id(SPA_META_Header), SPA_PARAM_META_size, SPA_POD_Int(sizeof(struct spa_meta_header))) };
    pw_stream_update_params(pw_flujo, ps, 2);
}

/* Formato pedido: BGRx/BGRA de cualquier tamaño; con `lineal`, en dma-buf con modificador LINEAR. */
static const struct spa_pod *pide_formato(struct spa_pod_builder *pb, int lineal) {
    struct spa_pod_frame f, c;
    spa_pod_builder_push_object(pb, &f, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat);
    spa_pod_builder_add(pb,
        SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
        SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
        SPA_FORMAT_VIDEO_format, SPA_POD_CHOICE_ENUM_Id(3, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRA),
        SPA_FORMAT_VIDEO_size, SPA_POD_CHOICE_RANGE_Rectangle(&SPA_RECTANGLE(1280, 720), &SPA_RECTANGLE(1, 1),
                                                              &SPA_RECTANGLE(8192, 8192)),
        SPA_FORMAT_VIDEO_framerate, SPA_POD_CHOICE_RANGE_Fraction(&SPA_FRACTION(60, 1), &SPA_FRACTION(0, 1),
                                                                  &SPA_FRACTION(1000, 1)), 0);
    if (lineal) {
        spa_pod_builder_prop(pb, SPA_FORMAT_VIDEO_modifier, SPA_POD_PROP_FLAG_MANDATORY | SPA_POD_PROP_FLAG_DONT_FIXATE);
        spa_pod_builder_push_choice(pb, &c, SPA_CHOICE_Enum, 0);
        spa_pod_builder_long(pb, 0); spa_pod_builder_long(pb, 0); /* DRM_FORMAT_MOD_LINEAR (predeterminado y único) */
        spa_pod_builder_pop(pb, &c);
    }
    return spa_pod_builder_pop(pb, &f);
}

static const struct pw_stream_events eventos_flujo = {
    PW_VERSION_STREAM_EVENTS,
    .param_changed = al_cambiar_param, .add_buffer = al_agregar, .remove_buffer = al_quitar, .process = al_procesar,
};

static void conecta_pipewire(uint32_t nodo) {
    pw_flujo = pw_stream_new_simple(pw_main_loop_get_loop(pw_bucle), "ubuntu-movil-vista",
                                    pw_properties_new(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture", NULL),
                                    &eventos_flujo, NULL);
    uint8_t mem[2048]; struct spa_pod_builder pb = SPA_POD_BUILDER_INIT(mem, sizeof mem);
    /* Primero sin copias (si mutter tiene el parche y la app reserva búferes); si no, memfd con copia. */
    const struct spa_pod *p[2]; int n = 0;
    if (getenv("UBUNTU_MOVIL_BUFERES")) p[n++] = pide_formato(&pb, 1);
    p[n++] = pide_formato(&pb, 0);
    if (pw_stream_connect(pw_flujo, PW_DIRECTION_INPUT, nodo, PW_STREAM_FLAG_AUTOCONNECT, p, n) < 0) {
        fprintf(stderr, "puente: no se pudo conectar a PipeWire\n"); exit(1);
    }
}

/* ---------- eventos desde la app ---------- */
static void suelta_cliente(void) {
    g_source_remove(fuente_cliente); close(cliente); cliente = -1;
    for (int i = 0; i < EN_APP_MAX; i++) { devuelve(en_app[i]); en_app[i] = NULL; } /* el pendiente se queda */
    fprintf(stderr, "puente: la app se desconectó\n");
}

static gboolean lee_app(int fd, GIOCondition cond, gpointer datos) {
    struct vista_evento e;
    ssize_t n = recv(cliente, &e, sizeof e, 0);
    if (n != sizeof e) { suelta_cliente(); return G_SOURCE_CONTINUE; } /* suelta_cliente ya quitó la fuente */
    switch (e.tipo) {
    case VISTA_LISTO:
        for (int i = 0; i < EN_APP_MAX; i++)
            if (en_app[i] && ((struct mio *)en_app[i]->user_data)->id == e.a) { devuelve(en_app[i]); en_app[i] = NULL; }
        if (pendiente && libre_en_app() >= 0) { struct pw_buffer *b = pendiente; pendiente = NULL; manda(b); }
        break;
    case VISTA_TOQUE_BAJA: if (!marca_toque) marca_toque = g_get_monotonic_time();
                           inyecta("NotifyTouchDown", g_variant_new("(sudd)", flujo, e.a, (double)e.x, (double)e.y)); break;
    case VISTA_TOQUE_MUEVE: inyecta("NotifyTouchMotion", g_variant_new("(sudd)", flujo, e.a, (double)e.x, (double)e.y)); break;
    case VISTA_TOQUE_SUBE: inyecta("NotifyTouchUp", g_variant_new("(u)", e.a)); break;
    case VISTA_TECLA: inyecta("NotifyKeyboardKeysym", g_variant_new("(ub)", e.a, e.x != 0)); break;
    case VISTA_PUNTERO: inyecta("NotifyPointerMotionAbsolute", g_variant_new("(sdd)", flujo, (double)e.x, (double)e.y)); break;
    case VISTA_BOTON: inyecta("NotifyPointerButton", g_variant_new("(ib)", (int)e.a, e.x != 0)); break;
    case VISTA_RUEDA: inyecta("NotifyPointerAxisDiscrete", g_variant_new("(ui)", e.a, (int)e.x)); break;
    }
    return G_SOURCE_CONTINUE;
}


static gboolean acepta(int fd, GIOCondition cond, gpointer datos) {
    int c = accept4(servidor, NULL, NULL, SOCK_CLOEXEC);
    if (c < 0) return G_SOURCE_CONTINUE;
    if (cliente >= 0) suelta_cliente();
    cliente = c;
    app_actual++; /* la app nueva no tiene ningún descriptor: se reenvían */
    fprintf(stderr, "puente: app conectada\n");
    fuente_cliente = g_unix_fd_add(cliente, G_IO_IN | G_IO_HUP | G_IO_ERR, lee_app, NULL);
    if (pendiente) { struct pw_buffer *b = pendiente; pendiente = NULL; manda(b); } /* que vea algo enseguida */
    if (!iniciada) {
        iniciada = TRUE;
        if (sesion_rd) llama(sesion_rd, "org.gnome.Mutter.RemoteDesktop.Session", "Start", NULL, NULL);
        else llama(sesion_sc, "org.gnome.Mutter.ScreenCast.Session", "Start", NULL, NULL);
        fprintf(stderr, "puente: sesión iniciada%s\n", sesion_rd ? "" : " (entrada directa)");
        /* mutter crea el teclado virtual con la primera tecla y esa se pierde: un Shift suelto lo crea sin escribir */
        inyecta("NotifyKeyboardKeysym", g_variant_new("(ub)", 0xffe1, TRUE));
        inyecta("NotifyKeyboardKeysym", g_variant_new("(ub)", 0xffe1, FALSE));
    }
    return G_SOURCE_CONTINUE;
}

/* ---------- arranque ---------- */
static void al_flujo_listo(GDBusConnection *c, const char *de, const char *ruta, const char *iface,
                           const char *senal, GVariant *params, gpointer datos) {
    uint32_t nodo; g_variant_get(params, "(u)", &nodo);
    fprintf(stderr, "puente: nodo de PipeWire %u\n", nodo);
    conecta_pipewire(nodo);
}

static gboolean itera_pipewire(int fd, GIOCondition cond, gpointer datos) {
    pw_loop_iterate(pw_main_loop_get_loop(pw_bucle), 0);
    return G_SOURCE_CONTINUE;
}

int main(void) {
    pw_init(NULL, NULL);
    GError *e = NULL;
    bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &e);
    if (!bus) { fprintf(stderr, "puente: sin bus de sesión: %s\n", e->message); return 1; }

    /* Captura del monitor (el primero: Meta-0); sin entrada directa, enlazada a una sesión de escritorio remoto */
    GVariantBuilder op; g_variant_builder_init(&op, G_VARIANT_TYPE("a{sv}"));
    if (!getenv("UBUNTU_MOVIL_BUFERES")) {
        GVariant *r = llama("/org/gnome/Mutter/RemoteDesktop", "org.gnome.Mutter.RemoteDesktop", "CreateSession", NULL, "(o)");
        g_variant_get(r, "(o)", &sesion_rd); g_variant_unref(r);
        r = g_dbus_connection_call_sync(bus, "org.gnome.Mutter.RemoteDesktop", sesion_rd, "org.freedesktop.DBus.Properties",
                                        "Get", g_variant_new("(ss)", "org.gnome.Mutter.RemoteDesktop.Session", "SessionId"),
                                        G_VARIANT_TYPE("(v)"), 0, -1, NULL, &e);
        if (!r) { fprintf(stderr, "puente: SessionId: %s\n", e->message); return 1; }
        GVariant *v; g_variant_get(r, "(v)", &v);
        g_variant_builder_add(&op, "{sv}", "remote-desktop-session-id", g_variant_new_string(g_variant_get_string(v, NULL)));
    }
    GVariant *r2 = llama("/org/gnome/Mutter/ScreenCast", "org.gnome.Mutter.ScreenCast", "CreateSession",
                         g_variant_new("(a{sv})", &op), "(o)");
    g_variant_get(r2, "(o)", &sesion_sc);
    g_variant_builder_init(&op, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&op, "{sv}", "cursor-mode", g_variant_new_uint32(1)); /* cursor dibujado en el cuadro */
    r2 = llama(sesion_sc, "org.gnome.Mutter.ScreenCast.Session", "RecordMonitor", g_variant_new("(sa{sv})", "", &op), "(o)");
    g_variant_get(r2, "(o)", &flujo);
    g_dbus_connection_signal_subscribe(bus, NULL, "org.gnome.Mutter.ScreenCast.Stream", "PipeWireStreamAdded", flujo,
                                       NULL, 0, al_flujo_listo, NULL, NULL);

    /* PipeWire dentro del bucle de GLib */
    pw_bucle = pw_main_loop_new(NULL);
    g_unix_fd_add(pw_loop_get_fd(pw_main_loop_get_loop(pw_bucle)), G_IO_IN, itera_pipewire, NULL);

    /* Socket para la app */
    servidor = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    struct sockaddr_un dir = { .sun_family = AF_UNIX };
    strcpy(dir.sun_path, VISTA_SOCK); unlink(VISTA_SOCK);
    if (bind(servidor, (void *)&dir, sizeof dir) || listen(servidor, 1)) { perror("puente: socket"); return 1; }
    g_unix_fd_add(servidor, G_IO_IN, acepta, NULL);

    fprintf(stderr, "puente: esperando la app en %s (la sesión arranca cuando se conecte)\n", VISTA_SOCK);
    g_main_loop_run(g_main_loop_new(NULL, FALSE));
}
