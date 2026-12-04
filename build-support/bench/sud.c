// ¿Funciona Syscall User Dispatch (SUD) en una app de Android? Atrapa las llamadas al sistema del propio proceso
// con SIGSYS, sin ptrace. Se compila y ejecuta dentro de Ubuntu en modo rápido (mismo filtro seccomp que la app):
//   gcc -O2 -o /tmp/sud sud.c && /tmp/sud
#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#ifndef PR_SET_SYSCALL_USER_DISPATCH
#define PR_SET_SYSCALL_USER_DISPATCH 59
#define PR_SYS_DISPATCH_OFF 0
#define PR_SYS_DISPATCH_ON 1
#define SYSCALL_DISPATCH_FILTER_ALLOW 0
#define SYSCALL_DISPATCH_FILTER_BLOCK 1
#endif
#ifndef SYS_USER_DISPATCH
#define SYS_USER_DISPATCH 2
#endif

static volatile char selector = SYSCALL_DISPATCH_FILTER_ALLOW;
static volatile long atrapadas, ultimo_nr, ultimo_code;

// Emula la llamada: no se ejecuta; se devuelve 4242 en x0.
static void manejador(int sig, siginfo_t *si, void *ctx) {
    (void)sig;
    selector = SYSCALL_DISPATCH_FILTER_ALLOW; // las llamadas del propio manejador (y rt_sigreturn) pasan
    atrapadas++; ultimo_nr = si->si_syscall; ultimo_code = si->si_code;
    ((ucontext_t *)ctx)->uc_mcontext.regs[0] = 4242;
    selector = SYSCALL_DISPATCH_FILTER_BLOCK;
}

static double ahora(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

int main(void) {
    struct utsname u; uname(&u); printf("kernel: %s\n", u.release);
    struct sigaction sa = {0};
    sa.sa_sigaction = manejador; sa.sa_flags = SA_SIGINFO; sigemptyset(&sa.sa_mask);
    sigaction(SIGSYS, &sa, 0);

    int r = prctl(PR_SET_SYSCALL_USER_DISPATCH, PR_SYS_DISPATCH_ON, 0, 0, &selector);
    printf("1. prctl(PR_SET_SYSCALL_USER_DISPATCH): %s\n", r == 0 ? "ACEPTADO" : strerror(errno));
    if (r) return 1;

    selector = SYSCALL_DISPATCH_FILTER_BLOCK;
    long v = syscall(SYS_getppid);
    selector = SYSCALL_DISPATCH_FILTER_ALLOW;
    printf("2. atrapadas=%ld nr=%ld (getppid=%d) si_code=%ld (SYS_USER_DISPATCH=%d)\n",
           atrapadas, ultimo_nr, SYS_getppid, ultimo_code, SYS_USER_DISPATCH);
    printf("3. getppid devolvió %ld (4242 = emulada; real = %d)\n", v, getppid());

    // Coste: N llamadas reales frente a N atrapadas y emuladas
    enum { N = 200000 };
    double t = ahora();
    for (int i = 0; i < N; i++) syscall(SYS_getppid);
    double real = (ahora() - t) / N * 1e9;
    selector = SYSCALL_DISPATCH_FILTER_BLOCK;
    t = ahora();
    for (int i = 0; i < N; i++) syscall(SYS_getppid);
    double sud = (ahora() - t) / N * 1e9;
    selector = SYSCALL_DISPATCH_FILTER_ALLOW;
    printf("4. coste por llamada: real %.0f ns, atrapada con SUD %.0f ns (atrapadas en total: %ld)\n", real, sud, atrapadas);
    prctl(PR_SET_SYSCALL_USER_DISPATCH, PR_SYS_DISPATCH_OFF, 0, 0, 0);
    return 0;
}
