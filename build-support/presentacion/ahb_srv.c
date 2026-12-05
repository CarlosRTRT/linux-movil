/*
 * Prueba de concepto (lado Android, NDK): ¿puede la GPU, desde Ubuntu, dibujar en un búfer nativo de Android?
 *
 * Reserva un AHardwareBuffer, saca su dma-buf (enviando su handle a un socketpair propio, la vía pública de la NDK) y
 * se lo pasa a vk_cliente (Ubuntu, Vulkan/Turnip) por el socket abstracto @ahb-poc junto con ancho, alto y stride.
 * Cuando el cliente avisa, lee el búfer con la CPU y comprueba el patrón: fondo azul y un degradado en
 * x 50..305, y 100..199 con (x & 255, y & 255, 128). Si cuadra, la memoria es la misma y la disposición es lineal.
 *
 * Compilar (NDK): clang --target=aarch64-linux-android26 -O2 -o ahb_srv ahb_srv.c -lnativewindow
 */
#include <android/hardware_buffer.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define W 640
#define H 360

struct info { uint32_t w, h, stride_bytes, fds; };

static int recibe_fds(int s, int *fds, int max) {
    char datos[4096], ctl[CMSG_SPACE(sizeof(int) * 16)];
    struct iovec io = { datos, sizeof datos };
    struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl };
    ssize_t n = recvmsg(s, &m, 0);
    int k = 0;
    for (struct cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
        if (c->cmsg_type == SCM_RIGHTS)
            for (size_t i = 0; i < (c->cmsg_len - CMSG_LEN(0)) / sizeof(int) && k < max; i++)
                fds[k++] = ((int *)CMSG_DATA(c))[i];
    printf("handle: %zd bytes de datos, %d fds\n", n, k);
    return k;
}

static int envia_fd(int s, const void *datos, size_t len, int fd) {
    char ctl[CMSG_SPACE(sizeof(int))] = {0};
    struct iovec io = { (void *)datos, len };
    struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl };
    struct cmsghdr *c = CMSG_FIRSTHDR(&m);
    c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(c), &fd, sizeof fd);
    return sendmsg(s, &m, 0) < 0 ? -1 : 0;
}

int main(void) {
    AHardwareBuffer_Desc d = { .width = W, .height = H, .layers = 1, .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
        .usage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT |
                 AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN };
    AHardwareBuffer *b;
    if (AHardwareBuffer_allocate(&d, &b)) { puts("ERROR: AHardwareBuffer_allocate"); return 1; }
    AHardwareBuffer_describe(b, &d);
    printf("AHardwareBuffer %ux%u, stride %u px\n", d.width, d.height, d.stride);

    int sp[2], fds[16];
    socketpair(AF_UNIX, SOCK_STREAM, 0, sp);
    if (AHardwareBuffer_sendHandleToUnixSocket(b, sp[0])) { puts("ERROR: sendHandleToUnixSocket"); return 1; }
    int n = recibe_fds(sp[1], fds, 16);
    if (n < 1) { puts("ERROR: sin fds"); return 1; }
    char ruta[128] = {0}, enlace[64];
    snprintf(enlace, sizeof enlace, "/proc/self/fd/%d", fds[0]);
    readlink(enlace, ruta, sizeof ruta - 1);
    off_t tam = lseek(fds[0], 0, SEEK_END);
    printf("fd[0] -> %s, %lld bytes (esperado al menos %u)\n", ruta, (long long)tam, d.stride * d.height * 4);

    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    const char nombre[] = "\0ahb-poc";
    memcpy(a.sun_path, nombre, sizeof nombre - 1);
    if (bind(s, (struct sockaddr *)&a, sizeof(sa_family_t) + sizeof nombre - 1) || listen(s, 1)) {
        puts("ERROR: bind"); return 1;
    }
    puts("esperando al cliente de Ubuntu en @ahb-poc...");
    fflush(stdout);
    int c = accept(s, NULL, NULL);
    struct info inf = { d.width, d.height, d.stride * 4, (uint32_t)n };
    envia_fd(c, &inf, sizeof inf, fds[0]);
    char ok = 0;
    if (read(c, &ok, 1) != 1 || ok != '1') { printf("el cliente falló (%c)\n", ok ? ok : '?'); return 1; }

    void *p;
    if (AHardwareBuffer_lock(b, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, -1, NULL, &p)) { puts("ERROR: lock"); return 1; }
    const uint8_t *px = p;
    int malos = 0, total = 0;
    for (uint32_t y = 0; y < H; y++)
        for (uint32_t x = 0; x < W; x++) {
            const uint8_t *q = px + y * d.stride * 4 + x * 4;
            int dentro = x >= 50 && x < 306 && y >= 100 && y < 200;
            uint8_t e[4] = { dentro ? x & 255 : 0, dentro ? y & 255 : 0, dentro ? 128 : 255, 255 };
            total++;
            if (memcmp(q, e, 4)) {
                if (malos < 5) printf("  (%u,%u) = %u,%u,%u,%u esperado %u,%u,%u,%u\n", x, y, q[0], q[1], q[2], q[3], e[0], e[1], e[2], e[3]);
                malos++;
            }
        }
    AHardwareBuffer_unlock(b, NULL);
    printf("RESULTADO: %d de %d píxeles distintos de lo esperado -> %s\n", malos, total, malos ? "FALLA" : "OK");
    return malos != 0;
}
