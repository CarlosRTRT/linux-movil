/*
 * libvista.so: la pantalla de GNOME en Wayland dentro de la app (lado Android de puente.c).
 * Un hilo se conecta a <rootfs>/tmp/vista.sock, recibe cuadros (memfd mapeado una vez por búfer) y los copia a
 * la Surface de la Activity; SurfaceFlinger los escala al tamaño de la pantalla. Los eventos de entrada se
 * mandan desde el hilo de la interfaz.
 *
 * Compilar (desde la raíz del repo):
 *   $NDK/toolchains/llvm/prebuilt/windows-x86_64/bin/clang --target=aarch64-linux-android26 -O2 -shared -fPIC \
 *     -Wl,-z,max-page-size=16384 -o app/src/main/jniLibs/arm64-v8a/libvista.so build-support/wayland/vista.c \
 *     -landroid -llog
 */
#include <jni.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <pthread.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include "vista.h"

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "vista", __VA_ARGS__)
#define HAL_BGRA_8888 5 /* formato de gralloc; no está en la NDK pero Qualcomm lo acepta */

static pthread_mutex_t candado = PTHREAD_MUTEX_INITIALIZER; /* protege ventana y geometría */
static ANativeWindow *ventana;
static int geo_ancho, geo_alto, geo_formato;
static volatile int sock = -1;
static volatile uint32_t mon_ancho, mon_alto;
static char ruta[108];
static struct vista_cuadro ultimo;           /* último cuadro recibido, para redibujarlo en una superficie nueva */
static const uint8_t *ultimo_px;

/* Búferes ya mapeados. ponytail: tabla fija; si se llena se descarta el más viejo (solo pasa si mutter
 * renegocia muchas veces). */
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

static void manda(uint32_t tipo, uint32_t a, float x, float y) {
    struct vista_evento e = { tipo, a, x, y };
    if (sock >= 0) send(sock, &e, sizeof e, MSG_NOSIGNAL);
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

static void *hilo(void *x) {
    for (;;) {
        int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        struct sockaddr_un dir = { .sun_family = AF_UNIX };
        strcpy(dir.sun_path, ruta);
        if (connect(s, (void *)&dir, sizeof dir) != 0) { close(s); usleep(500000); continue; }
        LOG("conectado a %s", ruta);
        memset(mapas, 0, sizeof mapas); /* ponytail: los mapas de la conexión anterior se pierden (raro) */
        sock = s;
        for (;;) {
            struct vista_cuadro c; int fd = -1;
            char ctl[CMSG_SPACE(sizeof(int))];
            struct iovec io = { &c, sizeof c };
            struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl };
            if (recvmsg(s, &m, MSG_CMSG_CLOEXEC) != sizeof c) break;
            struct cmsghdr *h = CMSG_FIRSTHDR(&m);
            if (h && h->cmsg_type == SCM_RIGHTS) memcpy(&fd, CMSG_DATA(h), sizeof fd);
            uint8_t *p = fd >= 0 ? guarda_mapa(c.id, fd, c.tam_mapa) : busca_mapa(c.id);
            mon_ancho = c.ancho; mon_alto = c.alto;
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
    pthread_t t; pthread_create(&t, NULL, hilo, NULL); pthread_detach(t);
}

JNIEXPORT void JNICALL Java_com_coddily_ubuntu_WaylandActivity_nativeSuperficie(JNIEnv *env, jclass k, jobject s) {
    pthread_mutex_lock(&candado);
    if (ventana) ANativeWindow_release(ventana);
    ventana = s ? ANativeWindow_fromSurface(env, s) : NULL;
    geo_ancho = geo_alto = 0; /* superficie nueva: volver a fijar geometría */
    pthread_mutex_unlock(&candado);
    /* mutter solo manda cuadros cuando algo cambia: la superficie nueva muestra el último que llegó.
     * ponytail: ese búfer ya volvió a mutter y puede estar a medio escribir; un cuadro raro hasta el siguiente. */
    if (s && ultimo_px) dibuja(&ultimo, ultimo_px);
}

/* Tamaño del monitor virtual (ancho << 16 | alto); 0 si todavía no llegó ningún cuadro. */
JNIEXPORT jint JNICALL Java_com_coddily_ubuntu_WaylandActivity_nativeTamano(JNIEnv *env, jclass k) {
    return (jint)(mon_ancho << 16 | mon_alto);
}

JNIEXPORT void JNICALL Java_com_coddily_ubuntu_WaylandActivity_nativeEvento(JNIEnv *env, jclass k, jint tipo, jint a,
                                                                           jfloat x, jfloat y) {
    manda(tipo, a, x, y);
}
