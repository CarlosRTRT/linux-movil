// Pila de cada hilo a pedido, sin depurador: el kernel de algunos teléfonos (Samsung) no deja leer la memoria de otro
// proceso, así que gdb no desenrolla. Cargado con LD_PRELOAD, al recibir SIGUSR2 el hilo que la recibe la reenvía a los
// demás y cada hilo escribe su pila (backtrace de glibc) en /tmp/pila-<pid>.txt. Uso: kill -USR2 <pid>.
// Compilar en el rootfs: gcc -O1 -g -shared -fPIC -o /usr/local/lib/pila.so pila.c
#define _GNU_SOURCE
#include <dirent.h>
#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

static void handler(int sig) {
    (void)sig;
    pid_t pid = getpid(), tid = (pid_t)syscall(SYS_gettid);
    char path[64], comm[32] = "?", head[96];
    snprintf(path, sizeof path, "/tmp/pila-%d.txt", pid);
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return;
    snprintf(head, sizeof head, "/proc/self/task/%d/comm", tid);
    int c = open(head, O_RDONLY);
    if (c >= 0) { ssize_t n = read(c, comm, sizeof comm - 1); comm[n > 0 ? n - 1 : 0] = 0; close(c); }
    void *f[64];
    int n = backtrace(f, 64);
    int len = snprintf(head, sizeof head, "\n== hilo %d (%s)\n", tid, comm);
    if (write(fd, head, len) < 0) { close(fd); return; }
    backtrace_symbols_fd(f, n, fd);
    close(fd);
    static time_t ultima; // el primer hilo que la recibe (cualquiera: kill no elige) la reparte al resto
    if (time(NULL) - ultima < 3) return;
    ultima = time(NULL);
    DIR *d = opendir("/proc/self/task");
    struct dirent *e;
    while (d && (e = readdir(d)))
        if (atoi(e->d_name) > 0 && atoi(e->d_name) != tid) syscall(SYS_tgkill, pid, atoi(e->d_name), SIGUSR2);
    if (d) closedir(d);
}

__attribute__((constructor)) static void pila_init(void) {
    void *f[1];
    backtrace(f, 1); // carga libgcc ahora, no dentro del manejador
    struct sigaction sa = { .sa_handler = handler, .sa_flags = SA_RESTART };
    sigaction(SIGUSR2, &sa, NULL);
}
