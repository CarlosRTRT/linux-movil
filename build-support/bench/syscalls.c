// Dice qué llamadas al sistema mata el filtro seccomp de las apps (SIGSYS), probándolas una a una en un hijo.
// Solo las que usa glibc al arrancar y otras comunes; con argumentos inválidos, para que no hagan nada.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <errno.h>

static struct { const char *n; long nr; } L[] = {
    {"rseq", 293}, {"set_robust_list", 99}, {"get_robust_list", 100}, {"set_tid_address", 96},
    {"getrandom", 278}, {"prlimit64", 261}, {"newfstatat", 79}, {"readlinkat", 78}, {"statx", 291},
    {"faccessat", 48}, {"faccessat2", 439}, {"clone3", 435}, {"clone", 220}, {"futex", 98},
    {"mmap", 222}, {"mprotect", 226}, {"brk", 214}, {"openat", 56}, {"openat2", 437}, {"pread64", 67},
    {"ioctl", 29}, {"fcntl", 25}, {"rt_sigaction", 134}, {"rt_sigprocmask", 135}, {"sigaltstack", 132},
    {"getpid", 172}, {"gettid", 178}, {"uname", 160}, {"sysinfo", 179}, {"getcwd", 17},
    {"madvise", 233}, {"mremap", 216}, {"membarrier", 283}, {"arch_prctl-like prctl", 167},
    {"sched_getaffinity", 123}, {"sched_yield", 124}, {"pipe2", 59}, {"eventfd2", 19}, {"epoll_create1", 20},
    {"memfd_create", 279}, {"copy_file_range", 285}, {"close_range", 436}, {"execveat", 281},
    {"userfaultfd", 282}, {"pidfd_open", 434}, {"rseq-flags", 293}, {"mlock2", 284}, {"renameat2", 276},
    {"getdents64", 61}, {"unlinkat", 35}, {"socket", 198}, {"wait4", 260}, {"waitid", 95},
};

int main(void) {
    for (unsigned i = 0; i < sizeof L / sizeof *L; i++) {
        pid_t p = fork();
        if (p == 0) { long r = syscall(L[i].nr, 0, 0, 0, 0, 0, 0); _exit(r == -1 && errno == ENOSYS ? 77 : 0); }
        int st; waitpid(p, &st, 0);
        const char *v = WIFSIGNALED(st) ? (WTERMSIG(st) == SIGSYS ? "MATADO por seccomp (SIGSYS)" : "señal otra")
                        : (WEXITSTATUS(st) == 77 ? "ENOSYS" : "ok");
        if (strcmp(v, "ok")) printf("%-22s %3ld  %s\n", L[i].n, L[i].nr, v);
    }
    puts("fin");
    return 0;
}
