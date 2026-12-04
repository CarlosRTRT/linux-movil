// Sin Syscall User Dispatch (el kernel 5.15 arm64 no lo tiene), ¿se puede atrapar llamadas con seccomp?
// H1: el filtro de Android usa SECCOMP_RET_TRAP (no KILL): con un manejador de SIGSYS se sobrevive y se emula.
// H2: un filtro propio con RET_TRAP para getppid, salvo si la llamada sale de nuestra «puerta» (filtro por la
//     dirección de la instrucción), y su coste por llamada.
// Dentro de Ubuntu en modo rápido: gcc -O2 -o /tmp/trap trap.c && /tmp/trap
#define _GNU_SOURCE
#include <errno.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

static volatile long atrapadas, nr, code;

// La «puerta»: la única instrucción svc desde la que el filtro propio deja pasar getppid.
extern char puerta_svc[];
__asm__(".text\n.global puerta\npuerta:\n mov x8, x0\n mov x0, x1\n mov x1, x2\n mov x2, x3\n"
        ".global puerta_svc\npuerta_svc:\n svc #0\n ret\n");
long puerta(long n, long a, long b, long c);

static void manejador(int sig, siginfo_t *si, void *ctx) {
    (void)sig;
    ucontext_t *uc = ctx;
    atrapadas++; nr = si->si_syscall; code = si->si_code;
    long n = si->si_syscall;
    if (n == SYS_getppid) // emular de verdad: repetirla desde la puerta
        uc->uc_mcontext.regs[0] = puerta(n, 0, 0, 0);
    else                  // las que bloquea Android: devolver -ENOSYS
        uc->uc_mcontext.regs[0] = -ENOSYS;
}

static double ahora(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    struct sigaction sa = {0};
    sa.sa_sigaction = manejador; sa.sa_flags = SA_SIGINFO | SA_NODEFER; sigemptyset(&sa.sa_mask);
    sigaction(SIGSYS, &sa, 0);

    // H1: llamadas que el filtro de Android bloquea
    long r1 = syscall(SYS_setgid, getgid());
    printf("H1 setgid: sobreviví, devolvió %ld, si_code=%ld (SYS_SECCOMP=1), atrapadas=%ld\n", r1, code, atrapadas);
    long r2 = syscall(SYS_set_robust_list, 0, 0);
    printf("H1 set_robust_list: devolvió %ld, nr=%ld\n", r2, nr);

    // H2: filtro propio
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) { printf("H2 no_new_privs: %s\n", strerror(errno)); return 1; }
    uint64_t ip = (uint64_t)puerta_svc + 4; // arm64: el kernel informa la instrucción siguiente al svc
    // (seccomp_data.instruction_pointer = pc tras el svc)
    struct sock_filter f[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_getppid, 0, 5),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, instruction_pointer)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (uint32_t)ip, 0, 3),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, instruction_pointer) + 4),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (uint32_t)(ip >> 32), 0, 1),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRAP),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    // Reordenado: si no es getppid -> ALLOW (última instrucción)
    f[1] = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_getppid, 0, 6);
    struct sock_fprog prog = { .len = sizeof f / sizeof *f, .filter = f };
    if (syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog)) { printf("H2 seccomp(): %s\n", strerror(errno)); return 1; }
    printf("H2 filtro propio instalado\n");

    long antes = atrapadas;
    long v = syscall(SYS_getppid);
    printf("H2 getppid atrapada: %s, devolvió %ld (real %ld)\n", atrapadas > antes ? "sí" : "NO", v, puerta(SYS_getppid, 0, 0, 0));

    enum { N = 200000 };
    double t = ahora();
    for (int i = 0; i < N; i++) puerta(SYS_getppid, 0, 0, 0);
    double real = (ahora() - t) / N * 1e9;
    t = ahora();
    for (int i = 0; i < N; i++) syscall(SYS_getppid);
    double trap = (ahora() - t) / N * 1e9;
    printf("H2 coste por llamada: directa %.0f ns, atrapada y repetida %.0f ns\n", real, trap);
    return 0;
}
