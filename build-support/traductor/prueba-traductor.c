/* Prueba del traductor: lista de cerrojos robustos, /proc/net/tcp, máscara de señales, argumentos contiguos y ejecutar
 * páginas modificadas de un archivo.
 * Dentro de Ubuntu en modo rápido: gcc -o prueba prueba-traductor.c && ./prueba uno dos tres */
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdlib.h>
#include <limits.h>
#include <pthread.h>
#include <sys/syscall.h>
#include <errno.h>
#include <arpa/inet.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
static volatile int llego; static void h(int s) { (void)s; llego++; }
static void *robusta(void *x) { /* vacía: apunta a sí misma; -32 es la distancia de glibc en 64 bits */
    long *l = 0; size_t n = 0; assert(!syscall(SYS_get_robust_list, 0, &l, &n)); assert(n == 24 && l[0] == (long)l && l[1] == -32); (void)x; return l;
}
static void conexiones(void) { /* nuestra conexión sale una sola vez (aunque esté duplicada) y con su inodo */
    struct sockaddr_in a = { AF_INET, 0, { htonl(INADDR_LOOPBACK) } }; socklen_t l = sizeof a; struct stat st; char b[256], e[32]; int n = 0, r;
    int s = socket(AF_INET, SOCK_STREAM, 0); assert(!bind(s, (void *)&a, l) && !listen(s, 1) && !getsockname(s, (void *)&a, &l) && !fstat(s, &st) && dup(s) > 0);
    sprintf(e, " 0100007F:%04X ", ntohs(a.sin_port)); FILE *f = fopen("/proc/net/tcp", "r"); assert(f);
    while (fgets(b, sizeof b, f)) { char *q = strstr(b, e); unsigned long i; if (q) { n++; assert(sscanf(q, "%*s %*s 0A %*s %*s %*s %*u %*u %lu", &i) == 1 && i == st.st_ino); } }
    assert(n == 1); fclose(f);
    if (!fork()) { /* como antes de Android 12, donde pidfd_getfd (438) está bloqueada: EACCES, no morir */
        struct sock_filter g[] = { BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 0), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 438, 0, 1), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRAP), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW) };
        struct sock_fprog p = { 4, g }; assert(!prctl(PR_SET_SECCOMP, 2, &p)); _exit(fopen("/proc/net/tcp", "r") ? 1 : errno);
    }
    wait(&r); assert(WIFEXITED(r) && WEXITSTATUS(r) == EACCES);
}
int main(int argc, char **argv, char **envp) {
    pthread_t t; void *otra; assert(!pthread_create(&t, 0, robusta, 0) && !pthread_join(t, &otra) && otra != robusta(0));
    conexiones();
    sigset_t b, v, p; signal(SIGUSR1, h); sigemptyset(&b); sigaddset(&b, SIGUSR1);
    assert(!sigprocmask(SIG_BLOCK, &b, &v)); assert(!sigismember(&v, SIGUSR1) && !sigismember(&v, SIGSYS));
    raise(SIGUSR1); assert(!llego); assert(!sigpending(&p) && sigismember(&p, SIGUSR1));
    assert(!sigprocmask(SIG_SETMASK, &v, 0)); assert(llego == 1);
    for (int i = 1; i < argc; i++) assert(argv[i] == argv[i - 1] + strlen(argv[i - 1]) + 1);
    assert(envp[0] == argv[argc - 1] + strlen(argv[argc - 1]) + 1);
    char r[PATH_MAX]; assert(realpath("/proc/self/exe", r) && strstr(r, strrchr(argv[0], '/') + 1));
    int f = open("prueba.tmp", O_RDWR | O_CREAT | O_TRUNC, 0600); assert(!ftruncate(f, 1 << 20));
    unsigned *c = mmap(0, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE, f, 0); assert(c != MAP_FAILED);
    c[0] = 0x528000e0; c[1] = 0xd65f03c0; /* mov w0, #7; ret */
    assert(!mprotect(c, 1 << 20, PROT_READ | PROT_EXEC)); __builtin___clear_cache((char *)c, (char *)(c + 2));
    assert(((int (*)(void))c)() == 7); unlink("prueba.tmp"); puts("traductor: bien"); return 0;
}
