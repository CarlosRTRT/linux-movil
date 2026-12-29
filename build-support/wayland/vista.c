/*
 * libvista.so: la pantalla de GNOME en Wayland dentro de la app (lado Android de puente.c).
 *
 * Sin copias: mutter (con mutter-buferes-app.patch) pide sus búferes a este lado por <rootfs>/tmp/vista-buf.sock.
 * Aquí se reservan como AHardwareBuffer y se le da su dma-buf; mutter dibuja el escritorio en ellos con la GPU y
 * puente avisa cuál está listo (por el inodo del dma-buf). Se muestra con ASurfaceTransaction: SurfaceFlinger toma
 * el búfer tal cual y lo escala a la pantalla. Cuando SurfaceFlinger suelta el anterior (su valla de liberación), se
 * le devuelve a puente.
 * Con copia (si mutter no tiene el parche): el cuadro llega en memfd y se copia a la Surface.
 *
 * Compilar (desde la raíz del repo; API 31 por ASurfaceControl_acquire):
 *   $NDK/toolchains/llvm/prebuilt/windows-x86_64/bin/clang --target=aarch64-linux-android31 -O2 -shared -fPIC \
 *     -Wl,-z,max-page-size=16384 -o app/src/main/jniLibs/arm64-v8a/libvista.so build-support/wayland/vista.c \
 *     -landroid -llog
 */
#include <jni.h>
#include <android/hardware_buffer.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <android/surface_control.h>
#include <fcntl.h>
#include <linux/sync_file.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include "vista.h"

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "vista", __VA_ARGS__)
#define HAL_BGRA_8888 5 /* formato de gralloc; no está en la NDK pero Qualcomm lo acepta */

static pthread_mutex_t candado = PTHREAD_MUTEX_INITIALIZER; /* protege ventana, sc y geometría */
static ANativeWindow *ventana;
static ASurfaceControl *sc;
static int geo_ancho, geo_alto, geo_formato;
static volatile int sock = -1, sock_entrada = -1;
static volatile uint32_t mon_ancho, mon_alto;
static char ruta[108], ruta_buferes[108], ruta_entrada[108];
static struct vista_cuadro ultimo;           /* último cuadro recibido, para redibujarlo en una superficie nueva */
static const uint8_t *ultimo_px;

/* La entrada va directo a mutter si su socket está (mutter-entrada-app.patch); si no, a puente (RemoteDesktop). */
static void manda(uint32_t tipo, uint32_t a, float x, float y) {
    struct vista_evento e = { tipo, a, x, y };
    int s = tipo != VISTA_LISTO && sock_entrada >= 0 ? sock_entrada : sock;
    if (s >= 0) send(s, &e, sizeof e, MSG_NOSIGNAL);
}

static void *hilo_entrada(void *x) {
    for (;;) {
        int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        struct sockaddr_un dir = { .sun_family = AF_UNIX };
        strcpy(dir.sun_path, ruta_entrada);
        if (connect(s, (void *)&dir, sizeof dir) != 0) { close(s); sleep(1); continue; }
        LOG("entrada directa a mutter");
        sock_entrada = s;
        char c; while (recv(s, &c, 1, 0) > 0) {} /* mutter no manda nada: solo se espera a que cierre */
        sock_entrada = -1; close(s);
    }
    return NULL;
}

/* ---------- búferes para mutter (AHardwareBuffer) ---------- */
/* ponytail: tabla fija; mutter pide unos pocos (16 como mucho) y los reusa mientras no cambie el tamaño. */
#define MAX_AHB 32
static struct { uint64_t inodo; AHardwareBuffer *b; } ahbs[MAX_AHB];
static pthread_mutex_t candado_ahb = PTHREAD_MUTEX_INITIALIZER;

static AHardwareBuffer *busca_ahb(uint64_t inodo) {
    AHardwareBuffer *b = NULL;
    pthread_mutex_lock(&candado_ahb);
    for (int i = 0; i < MAX_AHB; i++) if (ahbs[i].b && ahbs[i].inodo == inodo) b = ahbs[i].b;
    pthread_mutex_unlock(&candado_ahb);
    return b;
}

/* El dma-buf de un AHardwareBuffer: la NDK no lo da directo, pero serializa su handle por un socket y el primer fd
 * es el dma-buf (lineal si el búfer admite CPU). Mismo truco que el parche 0002 de termux-x11.
 * comprimido: las banderas de gralloc de Qualcomm, justo después de su marca «gmsm», dicen si quedó en UBWC. */
static int dma_buf_de(AHardwareBuffer *b, int *comprimido) {
    int sp[2], fd = -1;
    ssize_t n;
    uint32_t datos[256];
    char ctl[CMSG_SPACE(sizeof(int) * 16)];
    struct iovec io = { datos, sizeof datos };
    struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl };
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sp)) return -1;
    *comprimido = 0;
    if (AHardwareBuffer_sendHandleToUnixSocket(b, sp[0]) == 0 && (n = recvmsg(sp[1], &m, MSG_CMSG_CLOEXEC)) > 0) {
        for (ssize_t i = 0; i + 1 < n / 4; i++)
            if (datos[i] == 0x676d736d) { *comprimido = (datos[i + 1] & 0x08000000) != 0; break; }
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
                for (size_t i = 0; i < (c->cmsg_len - CMSG_LEN(0)) / sizeof(int); i++) {
                    int f = ((int *)CMSG_DATA(c))[i];
                    if (fd < 0) fd = f; else close(f);
                }
    }
    close(sp[0]); close(sp[1]);
    return fd;
}

/* Un pedido de mutter: reservar, guardar por inodo y responder con el paso y el dma-buf. En ABGR8888 se piden
 * comprimidos (UBWC, para dibujar directo en ellos: mutter-salida-app.patch): gralloc solo los da sin acceso de CPU, en
 * RGBA y con el bit propio de Qualcomm (VENDOR_0 = PRIVATE_ALLOC_UBWC). Si no salió comprimido, error. */
static void atiende_pedido(int c) {
    struct vista_pedido p;
    struct vista_respuesta r = { 0, -1 };
    int fd = -1, comprimido;
    if (recv(c, &p, sizeof p, 0) != sizeof p) return;
    int ubwc = p.formato_drm == VISTA_DRM_COMPRIMIDO;
    AHardwareBuffer_Desc d = {
        .width = p.ancho, .height = p.alto, .layers = 1,
        .format = ubwc ? AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM : HAL_BGRA_8888, /* XRGB8888/ARGB8888 de DRM */
        /* CPU_READ_RARELY obliga a que sea lineal; COMPOSER_OVERLAY deja que el HWC lo muestre sin componer */
        .usage = AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                 AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY |
                 (ubwc ? AHARDWAREBUFFER_USAGE_VENDOR_0 : AHARDWAREBUFFER_USAGE_CPU_READ_RARELY),
    };
    AHardwareBuffer *b = NULL;
    struct stat st;
    if (AHardwareBuffer_allocate(&d, &b) == 0 && (fd = dma_buf_de(b, &comprimido)) >= 0 &&
        (!ubwc || comprimido) && fstat(fd, &st) == 0) {
        AHardwareBuffer_describe(b, &d);
        pthread_mutex_lock(&candado_ahb);
        int i = 0;
        while (i < MAX_AHB && ahbs[i].b) i++;
        if (i == MAX_AHB) { /* ponytail: llena -> se pisa la primera (solo tras muchos cambios de tamaño) */
            i = 0; AHardwareBuffer_release(ahbs[0].b);
        }
        ahbs[i].inodo = st.st_ino; ahbs[i].b = b; b = NULL;
        pthread_mutex_unlock(&candado_ahb);
        r.paso = d.stride * 4; r.error = 0;
        LOG("búfer para mutter %ux%u paso %u%s inodo %llu", p.ancho, p.alto, r.paso, ubwc ? " comprimido" : "", (unsigned long long)st.st_ino);
    } else LOG("no se pudo reservar un búfer%s de %ux%u", ubwc ? " comprimido" : "", p.ancho, p.alto);
    if (b) AHardwareBuffer_release(b);
    char ctl[CMSG_SPACE(sizeof(int))] = {0};
    struct iovec io = { &r, sizeof r };
    struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1 };
    if (r.error == 0) {
        m.msg_control = ctl; m.msg_controllen = sizeof ctl;
        struct cmsghdr *h = CMSG_FIRSTHDR(&m);
        h->cmsg_level = SOL_SOCKET; h->cmsg_type = SCM_RIGHTS; h->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(h), &fd, sizeof fd);
    }
    sendmsg(c, &m, MSG_NOSIGNAL);
    if (fd >= 0) close(fd);
}

static int abre_buferes(void) {
    int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    struct sockaddr_un dir = { .sun_family = AF_UNIX };
    strcpy(dir.sun_path, ruta_buferes); unlink(ruta_buferes);
    if (bind(s, (void *)&dir, sizeof dir) || listen(s, 4)) { LOG("no se pudo abrir %s", ruta_buferes); close(s); return -1; }
    return s;
}

static void *hilo_buferes(void *x) {
    int s = (int)(intptr_t)x;
    while (s >= 0) {
        int c = accept4(s, NULL, NULL, SOCK_CLOEXEC);
        if (c < 0) continue;
        atiende_pedido(c);
        close(c);
    }
    return NULL;
}

/* ---------- latencia del toque a la pantalla ---------- */
/* Hora (CLOCK_MONOTONIC, ns) del último toque inicial sin cuadro todavía. El primer cuadro que llega después se toma
 * como su respuesta y se anota en logcat cuándo llegó y cuándo salió en pantalla.
 * ponytail: atribuye el cuadro siguiente, sea o no del toque; sirve para medir con el escritorio quieto. */
static volatile int64_t marca_toque;

static int64_t ahora(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000LL + t.tv_nsec; }

/* Cuándo se señaló una valla (sync_file): el momento en que el cuadro salió en pantalla. */
static int64_t hora_valla(int fd) {
    struct sync_fence_info f[8] = {0};
    struct sync_file_info i = { .num_fences = 8, .sync_fence_info = (uintptr_t)f };
    struct pollfd p = { fd, POLLIN, 0 };
    int64_t t = 0;
    poll(&p, 1, 1000);
    if (ioctl(fd, SYNC_IOC_FILE_INFO, &i) == 0)
        for (uint32_t k = 0; k < i.num_fences && k < 8; k++) if ((int64_t)f[k].timestamp_ns > t) t = f[k].timestamp_ns;
    close(fd);
    return t;
}

/* ---------- reloj de Android para mutter ---------- */
/* mutter (mutter-reloj-app.patch) no tiene vblank: lee de <rootfs>/tmp/vista-reloj cuándo tomó SurfaceFlinger el
 * último cuadro y el periodo de la pantalla, y con esa rejilla pone su reloj de cuadros en fase con el de Android. */
#define RELOJ_MAGIA 0x6a6f6c6572ULL /* "reloj" */
static int fd_reloj = -1;
static volatile int64_t periodo_ns;

static void publica_reloj(int64_t toma) {
    static int64_t base, periodo_base; /* toma de referencia: se mantiene mientras la fase no se corra más de 0,5 ms */
    int64_t p = periodo_ns;
    if (fd_reloj < 0 || toma <= 0 || !p) return;
    if (base && p == periodo_base) {
        int64_t e = (toma - base) % p;
        if (e > p / 2) e -= p; else if (e < -p / 2) e += p;
        if (e > -500000 && e < 500000) { if (toma - base < 10000000000LL) return; toma -= e; } /* el vaivén de SurfaceFlinger no mueve la rejilla */
    }
    base = toma; periodo_base = p;
    struct { uint64_t magia; int64_t toma_ns, periodo_ns; uint64_t control; } r =
        { RELOJ_MAGIA, toma, p, RELOJ_MAGIA ^ (uint64_t)toma ^ (uint64_t)p };
    pwrite(fd_reloj, &r, sizeof r, 0);
}

/* ---------- mostrar sin copias ---------- */
struct anterior { uint32_t id; ASurfaceControl *sc; int64_t toque, llegada; };

/* SurfaceFlinger ya mostró el cuadro nuevo: el anterior se devuelve cuando pase su valla de liberación. */
static void al_completar(void *ctx, ASurfaceTransactionStats *stats) {
    struct anterior *a = ctx;
    int64_t latch = ASurfaceTransactionStats_getLatchTime(stats);
    publica_reloj(latch);
    /* Fluidez, cada 600 cuadros: cuánto esperan a que SurfaceFlinger los tome, refrescos que repiten el cuadro
     * anterior (huecos de hasta 3; más largos son pausas) y cuadros que SurfaceFlinger tomó junto con otro */
    static int64_t espera, cuadros, primera, previa, repetidos, descartados;
    int64_t p = periodo_ns;
    if (latch > a->llegada) {
        if (previa && p) {
            int64_t d = latch - previa;
            if (d < p / 2) descartados++; else if (d < 3 * p) repetidos += (d + p / 2) / p - 1;
        }
        if (!primera) primera = latch;
        previa = latch; espera += latch - a->llegada; cuadros++;
    }
    if (cuadros == 600) {
        LOG("fluidez: 600 cuadros en %.2f s, espera a SurfaceFlinger %.1f ms, refrescos repetidos %lld, descartados %lld",
            (previa - primera) / 1e9, espera / 600 / 1e6, (long long)repetidos, (long long)descartados);
        espera = cuadros = primera = repetidos = descartados = 0;
    }
    if (a->toque) {
        int vp = ASurfaceTransactionStats_getPresentFenceFd(stats);
        int64_t pantalla = vp >= 0 ? hora_valla(vp) : 0;
        LOG("latencia: toque→cuadro %.1f ms, →tomado %.1f ms, →pantalla %.1f ms", (a->llegada - a->toque) / 1e6,
            (latch - a->toque) / 1e6, pantalla ? (pantalla - a->toque) / 1e6 : -1.0);
    }
    int valla = ASurfaceTransactionStats_getPreviousReleaseFenceFd(stats, a->sc);
    if (valla >= 0) { struct pollfd p = { valla, POLLIN, 0 }; poll(&p, 1, 1000); close(valla); }
    if (a->id) manda(VISTA_LISTO, a->id, 0, 0);
    ASurfaceControl_release(a->sc);
    free(a);
}

static uint32_t en_pantalla; /* id del cuadro que la app retiene (en pantalla o para mostrar al volver); con candado */

static void muestra_ahb(const struct vista_cuadro *c, AHardwareBuffer *b) {
    pthread_mutex_lock(&candado);
    if (!sc || !ventana) {
        /* Sin superficie: este cuadro se guarda para mostrarlo al volver y se devuelve el que se tenía. Devolver el
         * nuevo dejaba mostrar al volver un búfer que mutter ya estaba reusando (pantalla negra) y lo devolvía dos
         * veces, lo que desordenaba la cuenta de puente hasta trabar la imagen. */
        uint32_t viejo = en_pantalla != c->id ? en_pantalla : 0;
        en_pantalla = c->id;
        pthread_mutex_unlock(&candado);
        if (viejo) manda(VISTA_LISTO, viejo, 0, 0);
        return;
    }
    struct anterior *a = calloc(1, sizeof *a);
    a->id = en_pantalla != c->id ? en_pantalla : 0; /* redibujar el mismo no suelta nada */
    int64_t m = marca_toque, n = ahora();
    a->llegada = n;
    if (m) { marca_toque = 0; if (n - m < 500000000LL) a->toque = m; } /* más de 0,5 s: no era suyo */
    a->sc = sc; ASurfaceControl_acquire(sc);
    ARect origen = { 0, 0, c->ancho, c->alto };
    ARect destino = { 0, 0, ANativeWindow_getWidth(ventana), ANativeWindow_getHeight(ventana) };
    ASurfaceTransaction *t = ASurfaceTransaction_create();
    ASurfaceTransaction_setBuffer(t, sc, b, -1); /* mutter ya terminó de dibujar (finish en el parche) */
    ASurfaceTransaction_setGeometry(t, sc, &origen, &destino, ANATIVEWINDOW_TRANSFORM_IDENTITY);
    ASurfaceTransaction_setBufferTransparency(t, sc, ASURFACE_TRANSACTION_TRANSPARENCY_OPAQUE);
    ASurfaceTransaction_setVisibility(t, sc, ASURFACE_TRANSACTION_VISIBILITY_SHOW);
    ASurfaceTransaction_setOnComplete(t, a, al_completar);
    ASurfaceTransaction_apply(t);
    ASurfaceTransaction_delete(t);
    en_pantalla = c->id;
    pthread_mutex_unlock(&candado);
}

/* ---------- con copia (memfd) ---------- */
#define MAX_MAPAS 16
static struct { uint32_t id, tam; uint8_t *p; } mapas[MAX_MAPAS];
static int prox_mapa;

static uint8_t *busca_mapa(uint32_t id) {
    for (int i = 0; i < MAX_MAPAS; i++) if (mapas[i].p && mapas[i].id == id) return mapas[i].p;
    return NULL;
}
static uint8_t *guarda_mapa(uint32_t id, int fd, uint32_t tam) {
    void *p = mmap(NULL, tam, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (p == MAP_FAILED) { LOG("mmap falló"); return NULL; }
    int i = prox_mapa++ % MAX_MAPAS;
    if (mapas[i].p) munmap(mapas[i].p, mapas[i].tam);
    mapas[i].id = id; mapas[i].tam = tam; mapas[i].p = p;
    return p;
}

/* Copia el cuadro a la ventana. BGRA directo si gralloc lo acepta; si no, RGBX intercambiando canales. */
static void dibuja(const struct vista_cuadro *c, const uint8_t *px) {
    pthread_mutex_lock(&candado);
    if (!ventana) goto fin;
    if (geo_ancho != (int)c->ancho || geo_alto != (int)c->alto) {
        geo_formato = ANativeWindow_setBuffersGeometry(ventana, c->ancho, c->alto, HAL_BGRA_8888) == 0
                    ? HAL_BGRA_8888 : AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM;
        if (geo_formato != HAL_BGRA_8888)
            ANativeWindow_setBuffersGeometry(ventana, c->ancho, c->alto, geo_formato);
        geo_ancho = c->ancho; geo_alto = c->alto;
        LOG("geometría %ux%u formato %d", c->ancho, c->alto, geo_formato);
    }
    ANativeWindow_Buffer b;
    if (ANativeWindow_lock(ventana, &b, NULL) != 0) {
        if (geo_formato == HAL_BGRA_8888) { /* gralloc no lo quiso al bloquear: probar RGBX */
            geo_formato = AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM;
            ANativeWindow_setBuffersGeometry(ventana, c->ancho, c->alto, geo_formato);
            LOG("BGRA rechazado, uso RGBX");
        }
        goto fin;
    }
    uint32_t filas = c->alto < (uint32_t)b.height ? c->alto : (uint32_t)b.height;
    uint32_t ancho = c->ancho < (uint32_t)b.width ? c->ancho : (uint32_t)b.width;
    for (uint32_t y = 0; y < filas; y++) {
        const uint8_t *o = px + (size_t)y * c->paso;
        uint8_t *d = (uint8_t *)b.bits + (size_t)y * b.stride * 4;
        if (geo_formato == HAL_BGRA_8888) memcpy(d, o, ancho * 4);
        else for (uint32_t x = 0; x < ancho; x++, o += 4, d += 4) { d[0] = o[2]; d[1] = o[1]; d[2] = o[0]; d[3] = 255; }
    }
    ANativeWindow_unlockAndPost(ventana);
fin:
    pthread_mutex_unlock(&candado);
}

/* ---------- cuadros desde puente ---------- */
static void *hilo(void *x) {
    for (;;) {
        int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        struct sockaddr_un dir = { .sun_family = AF_UNIX };
        strcpy(dir.sun_path, ruta);
        if (connect(s, (void *)&dir, sizeof dir) != 0) { close(s); usleep(500000); continue; }
        LOG("conectado a %s", ruta);
        memset(mapas, 0, sizeof mapas); /* ponytail: los mapas de la conexión anterior se pierden (raro) */
        en_pantalla = 0;
        sock = s;
        for (;;) {
            struct vista_cuadro c; int fd = -1;
            char ctl[CMSG_SPACE(sizeof(int))];
            struct iovec io = { &c, sizeof c };
            struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl };
            if (recvmsg(s, &m, MSG_CMSG_CLOEXEC) != sizeof c) break;
            mon_ancho = c.ancho; mon_alto = c.alto;
            if (c.inodo) {
                AHardwareBuffer *b = busca_ahb(c.inodo);
                ultimo = c; ultimo_px = NULL;
                if (b) muestra_ahb(&c, b); else manda(VISTA_LISTO, c.id, 0, 0); /* búfer desconocido */
                continue;
            }
            struct cmsghdr *h = CMSG_FIRSTHDR(&m);
            if (h && h->cmsg_type == SCM_RIGHTS) memcpy(&fd, CMSG_DATA(h), sizeof fd);
            uint8_t *p = fd >= 0 ? guarda_mapa(c.id, fd, c.tam_mapa) : busca_mapa(c.id);
            if (p) { dibuja(&c, p + c.desde); ultimo = c; ultimo_px = p + c.desde; }
            manda(VISTA_LISTO, c.id, 0, 0);
        }
        LOG("puente desconectado");
        sock = -1; close(s);
    }
    return NULL;
}

JNIEXPORT void JNICALL Java_com_coddily_ubuntu_WaylandActivity_nativeIniciar(JNIEnv *env, jclass k, jstring r) {
    static int iniciado;
    if (iniciado++) return;
    const char *c = (*env)->GetStringUTFChars(env, r, NULL);
    strncpy(ruta, c, sizeof ruta - 1);
    (*env)->ReleaseStringUTFChars(env, r, c);
    /* el socket de búferes va al lado: .../tmp/vista.sock -> .../tmp/vista-buf.sock */
    strcpy(ruta_buferes, ruta);
    strcpy(strrchr(ruta_buferes, '/'), strrchr(VISTA_SOCK_BUFERES, '/'));
    char ruta_reloj[108];
    strcpy(ruta_reloj, ruta);
    strcpy(strrchr(ruta_reloj, '/'), "/vista-reloj");
    fd_reloj = open(ruta_reloj, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    strcpy(ruta_entrada, ruta);
    strcpy(strrchr(ruta_entrada, '/'), "/vista-entrada.sock");
    pthread_t t;
    /* El socket de búferes se abre antes de conectarse a mutter: él los pide apenas se conecta la app y, si no los
     * consigue, no insiste (escritorio en negro hasta volver a abrirlo). Abierto en su hilo, a veces llegaba tarde. */
    pthread_create(&t, NULL, hilo_buferes, (void *)(intptr_t)abre_buferes()); pthread_detach(t);
    pthread_create(&t, NULL, hilo, NULL); pthread_detach(t);
    pthread_create(&t, NULL, hilo_entrada, NULL); pthread_detach(t);
}

JNIEXPORT void JNICALL Java_com_coddily_ubuntu_WaylandActivity_nativeSuperficie(JNIEnv *env, jclass k, jobject s) {
    pthread_mutex_lock(&candado);
    if (sc) { ASurfaceControl_release(sc); sc = NULL; }
    if (ventana) ANativeWindow_release(ventana);
    ventana = s ? ANativeWindow_fromSurface(env, s) : NULL;
    if (ventana) sc = ASurfaceControl_createFromWindow(ventana, "ubuntu-movil-vista");
    geo_ancho = geo_alto = 0; /* superficie nueva: volver a fijar geometría */
    pthread_mutex_unlock(&candado);
    /* mutter solo manda cuadros cuando algo cambia: la superficie nueva muestra el último que llegó.
     * ponytail: con copia, ese búfer ya volvió a mutter y puede estar a medio escribir; un cuadro raro hasta el
     * siguiente. Sin copias el AHardwareBuffer sigue siendo nuestro hasta que SurfaceFlinger lo suelte. */
    if (!s) return;
    if (ultimo.inodo) { AHardwareBuffer *b = busca_ahb(ultimo.inodo); if (b) muestra_ahb(&ultimo, b); }
    else if (ultimo_px) dibuja(&ultimo, ultimo_px);
}

/* Tamaño del monitor virtual (ancho << 16 | alto); 0 si todavía no llegó ningún cuadro. */
JNIEXPORT jint JNICALL Java_com_coddily_ubuntu_WaylandActivity_nativeTamano(JNIEnv *env, jclass k) {
    return (jint)(mon_ancho << 16 | mon_alto);
}

JNIEXPORT void JNICALL Java_com_coddily_ubuntu_WaylandActivity_nativeEvento(JNIEnv *env, jclass k, jint tipo, jint a,
                                                                           jfloat x, jfloat y) {
    manda(tipo, a, x, y);
}

/* Frecuencia de la pantalla en Hz (cambia con la tasa adaptable), para el reloj de mutter. */
JNIEXPORT void JNICALL Java_com_coddily_ubuntu_WaylandActivity_nativeFrecuencia(JNIEnv *env, jclass k, jfloat hz) {
    periodo_ns = hz > 1 ? (int64_t)(1e9 / hz) : 0;
}

/* Toque inicial con su hora de Android (MotionEvent, CLOCK_MONOTONIC en ns), para medir la latencia. */
JNIEXPORT void JNICALL Java_com_coddily_ubuntu_WaylandActivity_nativeMarca(JNIEnv *env, jclass k, jlong t) {
    if (!marca_toque) marca_toque = t;
}
