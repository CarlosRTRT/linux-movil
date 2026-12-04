/*
 * fdat.so: arregla las llamadas «*at» (relativas a un descriptor de directorio) bajo fakechroot.
 * Un descriptor de directorio ya apunta al sitio real, y un nombre relativo no necesita traducción;
 * fakechroot lo traducía igualmente y fallaba (find, tar, rm -rf). Aquí, si dirfd != AT_FDCWD y la ruta es
 * relativa, se llama directo al kernel; si no, se reenvía a la función siguiente de la cadena (fakechroot).
 * Va ANTES que libfakechroot.so en LD_PRELOAD. Para glibc aarch64; se compila con el clang del NDK, sin cabeceras:
 *   clang --target=aarch64-linux-gnu -O2 -fPIC -shared -nostdlib -fno-stack-protector -fuse-ld=lld \
 *         -Wl,-soname,fdat.so -o fdat.so fdat.c
 */
void *dlsym(void *, const char *);
int *__errno_location(void);
char *getenv(const char *);
unsigned long strlen(const char *);
char *realpath(const char *, char *);
#define RTLD_NEXT ((void *)-1L)
#define AT_FDCWD (-100)
typedef __builtin_va_list va_list;

static long sc(long n, long a, long b, long c, long d, long e) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c,
                  x3 __asm__("x3") = d, x4 __asm__("x4") = e;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4) : "memory", "cc");
    return x0;
}
static long fin(long r) { if (r < 0 && r > -4096) { *__errno_location() = (int)-r; return -1; } return r; }
static int real(int fd, const char *p) { return fd != AT_FDCWD && p && p[0] != '/'; }
#define DIRFD(fd, p) ((p) && (p)[0] == '/' ? AT_FDCWD : (fd)) /* con ruta absoluta el descriptor sobra: a fakechroot solo se le da AT_FDCWD */
static const char *shm(const char *p, char *o);
#define NEXT(R, A, name) static R (*f)A; if (!f) f = (R (*)A)dlsym(RTLD_NEXT, name)

int fstatat(int fd, const char *p, void *st, int fl) {
    if (real(fd, p)) return fin(sc(79, fd, (long)p, (long)st, fl, 0));
    NEXT(int, (int, const char *, void *, int), "fstatat"); return f(DIRFD(fd, p), p, st, fl);
}
int fstatat64(int fd, const char *p, void *st, int fl) { return fstatat(fd, p, st, fl); }
int statx(int fd, const char *p, int fl, unsigned mask, void *st) {
    if (real(fd, p)) return fin(sc(291, fd, (long)p, fl, mask, (long)st));
    NEXT(int, (int, const char *, int, unsigned, void *), "statx"); return f(DIRFD(fd, p), p, fl, mask, st);
}
int openat(int fd, const char *p, int fl, ...) {
    va_list ap; __builtin_va_start(ap, fl); unsigned mode = __builtin_va_arg(ap, unsigned); __builtin_va_end(ap);
    { char o[4096]; if (shm(p, o)) return fin(sc(56, AT_FDCWD, (long)o, fl, mode, 0)); }
    if (real(fd, p)) return fin(sc(56, fd, (long)p, fl, mode, 0));
    NEXT(int, (int, const char *, int, ...), "openat"); return f(DIRFD(fd, p), p, fl, mode);
}
int openat64(int fd, const char *p, int fl, ...) {
    va_list ap; __builtin_va_start(ap, fl); unsigned mode = __builtin_va_arg(ap, unsigned); __builtin_va_end(ap);
    return openat(fd, p, fl, mode);
}
int unlinkat(int fd, const char *p, int fl) {
    { char o[4096]; if (shm(p, o)) return fin(sc(35, AT_FDCWD, (long)o, fl, 0, 0)); }
    if (real(fd, p)) return fin(sc(35, fd, (long)p, fl, 0, 0));
    NEXT(int, (int, const char *, int), "unlinkat"); return f(DIRFD(fd, p), p, fl);
}
int faccessat(int fd, const char *p, int mode, int fl) {
    if (real(fd, p)) return fin(sc(439, fd, (long)p, mode, fl, 0));
    NEXT(int, (int, const char *, int, int), "faccessat"); return f(DIRFD(fd, p), p, mode, fl);
}
/* /proc/self/exe apunta al cargador (libglibc-ld.so), no al programa: Firefox y otros se buscan a sí mismos ahí
 * y no encuentran sus archivos. Se devuelve la ruta del programa dentro de Ubuntu, sacada de /proc/self/cmdline:
 * el primer argumento tras las opciones del cargador (--library-path X, --argv0 X, --preload X...). */
static int es_exe(const char *p) {
    const char *e = "/proc/self/exe"; while (*e && *p == *e) { p++; e++; }
    return !*e && !*p;
}
static long exe_real(char *buf, unsigned long n) {
    static char cmd[8192]; long len = 0;
    long fd = sc(56, AT_FDCWD, (long)"/proc/self/cmdline", 0x80000, 0, 0);
    if (fd < 0) return -1;
    for (long r; len < (long)sizeof cmd - 1 && (r = sc(63, fd, (long)cmd + len, sizeof cmd - 1 - len, 0, 0)) > 0; ) len += r;
    sc(57, fd, 0, 0, 0, 0); cmd[len] = 0;
    char *a = cmd, *fin_ = cmd + len;
    unsigned long l0 = strlen(a);
    if (l0 < 14 || __builtin_memcmp(a + l0 - 14, "libglibc-ld.so", 14)) return -1; /* no lo lanzó el cargador */
    a += l0 + 1;
    while (a < fin_ && a[0] == '-' && a[1] == '-') {   /* opciones del cargador: --inhibit-cache va sola */
        int sola = !__builtin_memcmp(a, "--inhibit-cache", 16) || !__builtin_memcmp(a, "--list", 7) || !__builtin_memcmp(a, "--verify", 9);
        a += strlen(a) + 1; if (!sola && a < fin_) a += strlen(a) + 1;
    }
    if (a >= fin_) return -1;
    const char *base = getenv("FAKECHROOT_BASE"); unsigned long lb = base ? strlen(base) : 0;
    if (lb && !__builtin_memcmp(a, base, lb) && a[lb] == '/') a += lb;
    static char res[4096]; if (realpath(a, res)) a = res; /* como el kernel: ruta ya resuelta (firefox -> /usr/lib/firefox/firefox) */
    unsigned long l = strlen(a); if (l > n) l = n;
    __builtin_memcpy(buf, a, l);
    return (long)l;
}
long readlinkat(int fd, const char *p, char *buf, unsigned long n) {
    if (p && es_exe(p)) { long r = exe_real(buf, n); if (r >= 0) return r; }
    if (real(fd, p)) return fin(sc(78, fd, (long)p, (long)buf, n, 0));
    NEXT(long, (int, const char *, char *, unsigned long), "readlinkat"); return f(DIRFD(fd, p), p, buf, n);
}
long readlink(const char *p, char *buf, unsigned long n) {
    if (p && es_exe(p)) { long r = exe_real(buf, n); if (r >= 0) return r; }
    NEXT(long, (const char *, char *, unsigned long), "readlink"); return f(p, buf, n);
}
int mkdirat(int fd, const char *p, unsigned mode) {
    if (real(fd, p)) return fin(sc(34, fd, (long)p, mode, 0, 0));
    NEXT(int, (int, const char *, unsigned), "mkdirat"); return f(DIRFD(fd, p), p, mode);
}
int fchownat(int fd, const char *p, unsigned u, unsigned g, int fl) {
    if (real(fd, p)) return fin(sc(54, fd, (long)p, u, g, fl));
    NEXT(int, (int, const char *, unsigned, unsigned, int), "fchownat"); return f(DIRFD(fd, p), p, u, g, fl);
}
int fchmodat(int fd, const char *p, unsigned mode, int fl) {
    if (real(fd, p) && fl == 0) return fin(sc(53, fd, (long)p, mode, 0, 0));
    NEXT(int, (int, const char *, unsigned, int), "fchmodat"); return f(DIRFD(fd, p), p, mode, fl);
}
/* openat2 no tiene envoltorio en glibc: gnulib (tar, coreutils nuevos) lo llama con syscall() y fakechroot
 * no lo ve, así que abría rutas de Android. Con ENOSYS, gnulib vuelve a openat, que sí se traduce. */
long syscall(long n, ...) {
    /* 437 openat2 (ver arriba); 425-427 io_uring y 217/219 claves y 272 kcmp: el filtro seccomp de Android los mata;
     * con ENOSYS, libuv (node) y otros usan su alternativa. */
    if (n == 437 || (n >= 425 && n <= 427) || n == 217 || n == 219 || n == 272) { *__errno_location() = 38; return -1; }
    va_list ap; __builtin_va_start(ap, n);
    long a = __builtin_va_arg(ap, long), b = __builtin_va_arg(ap, long), c = __builtin_va_arg(ap, long),
         d = __builtin_va_arg(ap, long), e = __builtin_va_arg(ap, long), g = __builtin_va_arg(ap, long);
    __builtin_va_end(ap);
    NEXT(long, (long, ...), "syscall"); return f(n, a, b, c, d, e, g);
}
int utimensat(int fd, const char *p, const void *ts, int fl) {
    if (real(fd, p)) return fin(sc(88, fd, (long)p, (long)ts, fl, 0));
    NEXT(int, (int, const char *, const void *, int), "utimensat"); return f(DIRFD(fd, p), p, ts, fl);
}

/* POSIX_SPAWN_RESETIDS (lo pide make) hace que el hijo llame a setresgid, y el filtro seccomp de Android lo mata.
 * Aquí los ID reales y efectivos son iguales: quitar la opción no cambia nada. El resto lo hace fakechroot.
 * 336 = sizeof(posix_spawnattr_t) en glibc aarch64. */
int posix_spawnattr_getflags(const void *, short *);
int posix_spawnattr_setflags(void *, short);
static const void *sin_resetids(const void *at, char *copia) {
    short fl;
    if (!at || posix_spawnattr_getflags(at, &fl) != 0 || !(fl & 1)) return at;
    for (int i = 0; i < 336; i++) copia[i] = ((const char *)at)[i];
    posix_spawnattr_setflags(copia, fl & ~1);
    return copia;
}
int posix_spawn(int *pid, const char *ruta, const void *fa, const void *at, char *const av[], char *const ev[]) {
    char copia[336];
    NEXT(int, (int *, const char *, const void *, const void *, char *const[], char *const[]), "posix_spawn");
    return f(pid, ruta, fa, sin_resetids(at, copia), av, ev);
}
int posix_spawnp(int *pid, const char *file, const void *fa, const void *at, char *const av[], char *const ev[]) {
    char copia[336];
    NEXT(int, (int *, const char *, const void *, const void *, char *const[], char *const[]), "posix_spawnp");
    return f(pid, file, fa, sin_resetids(at, copia), av, ev);
}

/* El filtro seccomp de las apps mata setuid, setgid, setreuid, setregid, setresgid, setfsuid, setfsgid y setgroups
 * aunque no cambien nada (ncurses llama a setfsuid; make, vía posix_spawn, a setresgid). Si se pide el ID actual
 * (o -1) es un éxito sin tocar el kernel; si se intenta cambiarlo, EPERM, como en un kernel sin privilegios. */
static long uid_(void) { return sc(174, 0, 0, 0, 0, 0); }
static long gid_(void) { return sc(176, 0, 0, 0, 0, 0); }
static int igual(long pedido, long actual) { return pedido == -1 || (unsigned)pedido == (unsigned)actual; }
static int ok_o_eperm(int ok) { if (ok) return 0; *__errno_location() = 1; return -1; }
int setuid(unsigned u) { return ok_o_eperm(igual((int)u, uid_())); }
int setgid(unsigned g) { return ok_o_eperm(igual((int)g, gid_())); }
int setreuid(unsigned r, unsigned e) { return ok_o_eperm(igual((int)r, uid_()) && igual((int)e, uid_())); }
int setregid(unsigned r, unsigned e) { return ok_o_eperm(igual((int)r, gid_()) && igual((int)e, gid_())); }
int setresgid(unsigned r, unsigned e, unsigned s) { return ok_o_eperm(igual((int)r, gid_()) && igual((int)e, gid_()) && igual((int)s, gid_())); }
int setfsuid(unsigned u) { (void)u; return (int)uid_(); } /* devuelve el fsuid anterior, que es el uid */
int setfsgid(unsigned g) { (void)g; return (int)gid_(); }
int setgroups(unsigned long n, const unsigned *l) { (void)l; return ok_o_eperm(n == 0); }

/* /dev/shm: Android no lo tiene y /dev está excluido de la traducción (sus dispositivos son los reales).
 * Con PRoot la app monta files/shm ahí; aquí, las rutas /dev/shm/... van a $FDAT_SHM/... (Firefox crea ahí su
 * memoria compartida y, si falla, se cae). */
static char *cat_shm(char *o, const char *a, const char *b) {
    char *p = o; while (*a && p < o + 4000) *p++ = *a++; while (*b && p < o + 4095) *p++ = *b++; *p = 0; return o;
}
static const char *shm(const char *p, char *o) {
    const char *d = "/dev/shm/", *q = p, *s; int i = 0;
    if (!p) return 0;
    while (d[i] && q[i] == d[i]) i++;
    if (d[i] || !(s = getenv("FDAT_SHM"))) return 0;
    return cat_shm(o, s, p + 8);
}
int open(const char *p, int fl, ...) {
    va_list ap; __builtin_va_start(ap, fl); unsigned mode = __builtin_va_arg(ap, unsigned); __builtin_va_end(ap);
    char o[4096]; if (shm(p, o)) return fin(sc(56, AT_FDCWD, (long)o, fl, mode, 0));
    NEXT(int, (const char *, int, ...), "open"); return f(p, fl, mode);
}
int open64(const char *p, int fl, ...) {
    va_list ap; __builtin_va_start(ap, fl); unsigned mode = __builtin_va_arg(ap, unsigned); __builtin_va_end(ap);
    return open(p, fl, mode);
}
int unlink(const char *p) {
    char o[4096]; if (shm(p, o)) return fin(sc(35, AT_FDCWD, (long)o, 0, 0, 0));
    NEXT(int, (const char *), "unlink"); return f(p);
}
/* shm_open llama a open por dentro de glibc (no interceptable): se reimplementa sobre $FDAT_SHM. */
int shm_open(const char *n, int fl, unsigned mode) {
    const char *s = getenv("FDAT_SHM"); char o[4096];
    if (!s) { NEXT(int, (const char *, int, unsigned), "shm_open"); return f(n, fl, mode); }
    while (*n == '/') n++;
    cat_shm(o, s, "/"); cat_shm(o + strlen(o), n, "");
    return fin(sc(56, AT_FDCWD, (long)o, fl | 0x8000 /* O_NOFOLLOW */ | 0x80000 /* O_CLOEXEC */, mode, 0));
}
int shm_unlink(const char *n) {
    const char *s = getenv("FDAT_SHM"); char o[4096];
    if (!s) { NEXT(int, (const char *), "shm_unlink"); return f(n); }
    while (*n == '/') n++;
    cat_shm(o, s, "/"); cat_shm(o + strlen(o), n, "");
    return fin(sc(35, AT_FDCWD, (long)o, 0, 0, 0));
}

/* ls -l aborta («buffer overflow detected») en enlaces simbólicos: las versiones fortificadas que intercepta
 * fakechroot fallan sin llegar a llamar al kernel. Se hacen aquí con la misma comprobación que glibc y se
 * llama al readlink normal, que sí funciona. */
void __chk_fail(void);
long __readlink_chk(const char *p, char *buf, unsigned long n, unsigned long buflen) {
    if (n > buflen) __chk_fail();
    return readlink(p, buf, n);
}
long __readlinkat_chk(int fd, const char *p, char *buf, unsigned long n, unsigned long buflen) {
    if (n > buflen) __chk_fail();
    return readlinkat(fd, p, buf, n);
}

/* El filtro seccomp de las apps mata accept (202) pero deja accept4 (242), que con flags 0 es lo mismo
 * (bionic solo usa accept4). glibc en arm64 usa accept: el servidor ICE de xfce4-session moría al primer cliente. */
int accept(int fd, void *addr, unsigned *len) { return fin(sc(242, fd, (long)addr, (long)len, 0, 0)); }

/* Android no deja crear enlaces duros a las apps (EACCES/EPERM). iceauth bloquea su archivo con link() y lo
 * guarda con link(temporal, archivo) + unlink(temporal): sin enlaces, la autenticación ICE falla, los programas
 * no se registran en xfce4-session y este espera a que venza el plazo de cada grupo (el escritorio tardaba
 * 32 s en vez de 1,4 s). Alternativa: COPIAR creando el destino con O_EXCL. Sigue siendo exclusivo (falla con
 * EEXIST, como necesitan los bloqueos) y el contenido sobrevive al borrar el original. Diferencia con un enlace
 * duro real: después son dos archivos independientes. (Un enlace simbólico no sirve: queda roto.) */
long read(int, void *, unsigned long);
long write(int, const void *, unsigned long);
int close(int);
static int copiar(const char *o, const char *n) {
    int in = open(o, 0x80000 /* O_RDONLY|O_CLOEXEC */);
    if (in < 0) return -1;
    int out = open(n, 0x80000 | 0x41 | 0x80 /* O_CLOEXEC|O_WRONLY|O_CREAT|O_EXCL */, 0600);
    if (out < 0) { int e = *__errno_location(); close(in); *__errno_location() = e; return -1; }
    char b[65536]; long r;
    while ((r = read(in, b, sizeof b)) > 0) if (write(out, b, r) != r) { r = -1; break; }
    close(in); close(out);
    return r < 0 ? -1 : 0;
}
int link(const char *o, const char *n) {
    NEXT(int, (const char *, const char *), "link");
    int r = f(o, n), e = *__errno_location();
    if (r < 0 && (e == 1 || e == 13)) return copiar(o, n);
    return r;
}
int linkat(int fo, const char *o, int fn, const char *n, int fl) {
    NEXT(int, (int, const char *, int, const char *, int), "linkat");
    int r = f(DIRFD(fo, o), o, DIRFD(fn, n), n, fl), e = *__errno_location();
    if (r < 0 && (e == 1 || e == 13) && DIRFD(fo, o) == AT_FDCWD && DIRFD(fn, n) == AT_FDCWD) return copiar(o, n);
    return r;
}

/* Programas de Android (/system/bin/sh, proot en la carpeta de la app...): fakechroot los lanzaría con el cargador
 * de glibc y fallan (son de bionic). Van directos al kernel, que sí deja ejecutarlos. Lo usa el sudo del modo
 * rápido, que pasa a PRoot. */
extern char **environ;
static int de_android(const char *p) {
    static const char *pre[] = {"/system/", "/apex/", "/vendor/", "/data/app/"};
    for (unsigned i = 0; p && i < sizeof pre / sizeof *pre; i++) {
        const char *a = pre[i], *b = p; while (*a && *a == *b) { a++; b++; }
        if (!*a) return 1;
    }
    return 0;
}
int execve(const char *p, char *const av[], char *const ev[]) {
    if (de_android(p)) return fin(sc(221, (long)p, (long)av, (long)ev, 0, 0));
    NEXT(int, (const char *, char *const[], char *const[]), "execve"); return f(p, av, ev);
}
int execv(const char *p, char *const av[]) {
    if (de_android(p)) return fin(sc(221, (long)p, (long)av, (long)environ, 0, 0));
    NEXT(int, (const char *, char *const[]), "execv"); return f(p, av);
}
int execvp(const char *p, char *const av[]) {
    if (de_android(p)) return fin(sc(221, (long)p, (long)av, (long)environ, 0, 0));
    NEXT(int, (const char *, char *const[]), "execvp"); return f(p, av);
}
