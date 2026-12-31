/*
 * traductor: ejecuta programas de Ubuntu (o de otra distribución con glibc) en Android sin PRoot ni ptrace.
 *
 * Cómo funciona (detalles en docs/sin-proot.md, «Experimento: atrapar llamadas al sistema sin ptrace»):
 *  - Es un binario estático enlazado en una dirección fija (0x66_0000_0000). Un filtro seccomp propio deja pasar
 *    todo lo que sale de ese rango y atrapa (SIGSYS) las llamadas con rutas que hace el programa.
 *  - El manejador de SIGSYS traduce las rutas (/x -> <rootfs>/x) y repite la llamada desde aquí. También recibe las
 *    llamadas que bloquea el filtro de Android (usa SECCOMP_RET_TRAP) y las emula: set_robust_list, rseq, accept,
 *    las de credenciales... por eso la glibc del sistema funciona sin parchear.
 *  - Carga el programa y su cargador (ld.so) él mismo y salta a ellos, sin execve: así el manejador sigue puesto.
 *    Un execve del programa vuelve a ejecutar este binario con el programa nuevo.
 *
 * Uso: libtraductor.so <1|0> <rootfs> <programa> <argv0> [args...]
 *      1 = instalar el filtro (primera vez); 0 = ya está (lo hereda el proceso tras un execve atrapado).
 *
 * Sin libc: todo con llamadas al sistema directas. Se compila con el clang del NDK:
 *   clang --target=aarch64-linux-gnu -O2 -ffreestanding -fno-builtin -fno-stack-protector -nostdlib -static \
 *         -fno-pie -no-pie -fuse-ld=lld -Wl,--image-base=0x6600000000 -Wl,-z,max-page-size=16384 -Wl,-z,separate-loadable-segments \
 *         -o app/src/main/jniLibs/arm64-v8a/libtraductor.so build-support/traductor/traductor.c
 */
typedef unsigned long u64; typedef long i64; typedef unsigned int u32; typedef unsigned short u16; typedef unsigned char u8;
#define NULL ((void *)0)

/* ---------- llamadas al sistema (arm64) ---------- */
enum {
    SYS_getcwd = 17, SYS_inotify_add_watch = 27, SYS_mknodat = 33, SYS_mkdirat = 34, SYS_unlinkat = 35, SYS_symlinkat = 36,
    SYS_linkat = 37, SYS_renameat = 38, SYS_statfs = 43, SYS_truncate = 45, SYS_faccessat = 48, SYS_chdir = 49,
    SYS_fchmodat = 53, SYS_fchownat = 54, SYS_openat = 56, SYS_close = 57, SYS_read = 63, SYS_write = 64,
    SYS_pread64 = 67, SYS_readlinkat = 78, SYS_newfstatat = 79, SYS_exit = 93, SYS_exit_group = 94, SYS_utimensat = 88,
    SYS_rt_sigaction = 134, SYS_rt_sigprocmask = 135, SYS_setregid = 143, SYS_setgid = 144, SYS_setreuid = 145,
    SYS_setuid = 146, SYS_setresgid = 149, SYS_setfsuid = 151, SYS_setfsgid = 152, SYS_setgroups = 159,
    SYS_prctl = 167, SYS_getuid = 174, SYS_getgid = 176, SYS_bind = 200, SYS_connect = 203, SYS_accept = 202,
    SYS_munmap = 215, SYS_execve = 221, SYS_mmap = 222, SYS_mprotect = 226, SYS_accept4 = 242, SYS_renameat2 = 276,
    SYS_socket = 198, SYS_listen = 201, SYS_sendmsg = 211, SYS_recvmsg = 212, SYS_clone = 220, SYS_wait4 = 260,
    SYS_dup3 = 24, SYS_setsid = 157,
    SYS_getrandom = 278, SYS_execveat = 281, SYS_statx = 291, SYS_rseq = 293, SYS_set_robust_list = 99,
    SYS_get_robust_list = 100, SYS_gettid = 178, SYS_seccomp = 277, SYS_openat2 = 437, SYS_faccessat2 = 439, SYS_clone3 = 435,
    SYS_getxattr = 8, SYS_lgetxattr = 9, SYS_listxattr = 11, SYS_llistxattr = 12, SYS_setxattr = 5, SYS_lsetxattr = 6,
    SYS_removexattr = 14, SYS_lremovexattr = 15, SYS_io_uring_setup = 425, SYS_io_uring_enter = 426,
    SYS_io_uring_register = 427, SYS_keyctl = 219, SYS_add_key = 217, SYS_kcmp = 272, SYS_mount = 40, SYS_chroot = 51,
    SYS_fstat = 80, SYS_lseek = 62, SYS_getdents64 = 61, SYS_getsockname = 204, SYS_getpeername = 205, SYS_getsockopt = 209,
    SYS_memfd_create = 279, SYS_pidfd_open = 434, SYS_pidfd_getfd = 438,
    SYS_syslog = 116, SYS_acct = 89, SYS_fanotify_init = 262, SYS_name_to_handle_at = 264,
};
static i64 sc(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
    register i64 x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c,
                 x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}
#define S0(n) sc(n, 0, 0, 0, 0, 0, 0)
#define S1(n, a) sc(n, (i64)(a), 0, 0, 0, 0, 0)
#define S2(n, a, b) sc(n, (i64)(a), (i64)(b), 0, 0, 0, 0)
#define S3(n, a, b, c) sc(n, (i64)(a), (i64)(b), (i64)(c), 0, 0, 0)
#define S4(n, a, b, c, d) sc(n, (i64)(a), (i64)(b), (i64)(c), (i64)(d), 0, 0)
#define S5(n, a, b, c, d, e) sc(n, (i64)(a), (i64)(b), (i64)(c), (i64)(d), (i64)(e), 0)
#define S6(n, a, b, c, d, e, f) sc(n, (i64)(a), (i64)(b), (i64)(c), (i64)(d), (i64)(e), (i64)(f))

/* ---------- utilidades sin libc ---------- */
#define PAGINA 4096ul
#define BAJA(x) ((x) & ~(PAGINA - 1))
#define SUBE(x) (((x) + PAGINA - 1) & ~(PAGINA - 1))
static int error_mmap(i64 r) { return r < 0 && r > -4096; }
void *memcpy(void *d, const void *s, u64 n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, u64 n) { u8 *a = d; while (n--) *a++ = (u8)c; return d; }
static u64 slen(const char *s) { u64 n = 0; while (s[n]) n++; return n; }
static int prefijo(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }
static int igual(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
/* ¿p es d o empieza por d/ ? */
static int bajo(const char *p, const char *d) { u64 n = slen(d); return prefijo(p, d) && (p[n] == 0 || p[n] == '/'); }
static void escribe(const char *s) { S3(SYS_write, 2, s, slen(s)); }
static void muere_en(const char *ruta, const char *m) { /* «traductor: <ruta>: <motivo>» y fin */
    escribe("traductor: "); escribe(ruta); escribe(m); escribe("\n"); S1(SYS_exit_group, 127); for (;;);
}
static void muere(const char *m) { muere_en("", m); }

/* ---------- estado (por proceso: se copia con fork) ---------- */
#define RUTA 4096
static i64 robusta; /* de TPIDR_EL0 a la lista de cerrojos robustos de glibc */
static i64 hilo_tp(void) { i64 t; __asm__("mrs %0, tpidr_el0" : "=r"(t)); return t; }
static char raiz[RUTA];  static u64 nraiz;   /* rootfs en Android, p. ej. /data/user/0/.../files/rootfs */
static char raiz2[RUTA]; static u64 nraiz2;  /* la misma, como la nombra el kernel (getcwd): /data/data/... */
static char shm[RUTA];                       /* lo que PRoot monta como /dev/shm: <rootfs>/../shm */
static char yo[RUTA];                        /* ruta de este binario, para volver a ejecutarlo en un execve */
static char exe[RUTA];                       /* el programa, con ruta de Ubuntu: lo que ve /proc/self/exe */
static char sock[RUTA], conf[RUTA];          /* servidor de sudo: <files>/sudo.sock y la orden de PRoot, <files>/sudo-proot */
#define SUDO "/usr/local/lib/ubuntu-movil/rapido/sudo"

static void mueve(char *d, const char *s, u64 n) { /* como memmove */
    if (d < s) { while (n--) *d++ = *s++; } else { d += n; s += n; while (n--) *--d = *--s; }
}

/* Ruta de Ubuntu -> ruta de Android, en o (RUTA bytes). Rutas relativas: tal cual (el directorio actual ya es
 * real). Sin búferes intermedios: el manejador puede correr en pilas de señales pequeñas (Firefox usa 16 KB). */
static const char *traduce(const char *p, char *o) {
    if (!p || p[0] != '/') return p;
    /* normalizar en o + nraiz (el prefijo va delante): sin //, ., y .. que no sale de la raíz */
    char *n = o + nraiz; u64 k = 0, max = RUTA - nraiz - 2; n[0] = 0;
    for (const char *s = p; *s;) {
        while (*s == '/') s++;
        const char *c = s; while (*s && *s != '/') s++;
        u64 l = (u64)(s - c);
        if (l == 0 || (l == 1 && c[0] == '.')) continue;
        if (l == 2 && c[0] == '.' && c[1] == '.') { while (k > 0 && n[k] != '/') k--; n[k] = 0; continue; }
        if (k + l + 2 >= max) return p;
        n[k++] = '/'; memcpy(n + k, c, l); k += l; n[k] = 0;
    }
    if (k == 0) { n[0] = '/'; n[1] = 0; k = 1; }
    if (bajo(n, "/dev/shm")) { u64 a = slen(shm); if (a + k >= RUTA) return p; mueve(o + a, n + 8, k - 8 + 1); memcpy(o, shm, a); return o; }
    /* Android no tiene PCI ni deja leer esa lista, y libpci termina el programa si no puede: la prueba de GPU de
     * Firefox moría ahí y Firefox dibujaba todo con la CPU (cortes en video y al desplazar). Lista vacía. */
    if (bajo(n, "/proc/bus/pci/devices")) { memcpy(o, "/dev/null", 10); return o; }
    if (bajo(n, "/dev") || bajo(n, "/proc") || bajo(n, "/sys") || bajo(n, "/system") || bajo(n, "/apex") ||
        bajo(n, "/vendor") || bajo(n, "/data") || bajo(n, "/storage") || bajo(n, "/sdcard")) {
        mueve(o, n, k + 1); return o;               /* rutas de Android y dispositivos reales */
    }
    memcpy(o, raiz, nraiz);
    return o;
}
/* Ruta de Android -> de Ubuntu (getcwd, readlink de /proc/self/fd...): quitar el prefijo del rootfs. */
static i64 quita(char *b, i64 n, const char *r, u64 nr) {
    if (nr && n >= (i64)nr && prefijo(b, r) && (b[nr] == '/' || n == (i64)nr)) {
        i64 m = n - (i64)nr;
        if (m == 0) { b[0] = '/'; b[1] = 0; return 1; }
        for (i64 i = 0; i <= m; i++) b[i] = b[i + nr];
        return m;
    }
    return -1;
}
static i64 destraduce(char *b, i64 n) { /* n sin el 0 final; devuelve la nueva longitud */
    i64 m = quita(b, n, raiz, nraiz);
    if (m < 0) m = quita(b, n, raiz2, nraiz2);
    return m < 0 ? n : m;
}

/* ---------- señales ---------- */
#define SIGSYS 31
#define SA_SIGINFO 4u
#define SA_ONSTACK 0x08000000u
#define SA_RESTART 0x10000000u
struct ksa { void *h; u64 flags; void *restorer; u64 mask; };
struct sinfo { int signo, err, code; int pad; void *call_addr; int sysno; u32 arch; };
struct sigctx { u64 fault; u64 regs[31]; u64 sp, pc, pstate; };
struct uctx { u64 flags; void *link; void *ss_sp; int ss_flags; int pad; u64 ss_size; u64 mask; u8 pad2[120];
              struct sigctx mc __attribute__((aligned(16))); };
#define BIT_SIGSYS (1ul << (SIGSYS - 1))

static i64 credencial(i64 n, i64 a, i64 b, i64 c) {
    i64 u = S0(SYS_getuid), g = S0(SYS_getgid);
#define OK(x, v) ((x) == -1 || (u32)(x) == (u32)(v))
    switch (n) {
    case SYS_setuid: return OK(a, u) ? 0 : -1 /* EPERM */;
    case SYS_setgid: return OK(a, g) ? 0 : -1;
    case SYS_setreuid: return OK(a, u) && OK(b, u) ? 0 : -1;
    case SYS_setregid: return OK(a, g) && OK(b, g) ? 0 : -1;
    case SYS_setresgid: return OK(a, g) && OK(b, g) && OK(c, g) ? 0 : -1;
    case SYS_setfsuid: return u; /* devuelve el fsuid anterior */
    case SYS_setfsgid: return g;
    case SYS_setgroups: return a == 0 ? 0 : -1;
    }
    return -38;
#undef OK
}

/* execve atrapado: volver a ejecutar este binario con el programa nuevo (sin instalar otra vez el filtro). */
static u64 cpy(char *d, const char *s);
static i64 reejecuta(const char *prog, char *const *argv, char *const *envp, char *modo) {
    u64 n = 0, ne = 0; while (argv && argv[n]) n++; while (envp && envp[ne]) ne++;
    u64 tam = (n + ne + 4) * sizeof(char *) + RUTA * 2;
    char **nv = (char **)S6(SYS_mmap, 0, tam, 3 /* RW */, 0x22 /* PRIVATE|ANON */, -1, 0);
    if ((i64)nv < 0 && (i64)nv > -4096) return (i64)nv;
    char **nenv = nv + n + 2, *conf_tr = (char *)(nenv + ne + 2);
    if (n == 0) { nv[0] = (char *)prog; nv[1] = NULL; } else { for (u64 i = 0; i < n; i++) nv[i] = argv[i]; nv[n] = NULL; }
    /* TRADUCTOR=modo\x1frootfs\x1fprograma (la que hubiera, fuera) */
    u64 k = cpy(conf_tr, "TRADUCTOR="); k += cpy(conf_tr + k, modo); conf_tr[k++] = 0x1f;
    k += cpy(conf_tr + k, raiz); conf_tr[k++] = 0x1f;
    if (k + slen(prog) + 1 >= RUTA * 2) { S2(SYS_munmap, nv, tam); return -36; }
    cpy(conf_tr + k, prog);
    u64 j = 0; for (u64 i = 0; i < ne; i++) if (!prefijo(envp[i], "TRADUCTOR=")) nenv[j++] = envp[i];
    nenv[j++] = conf_tr; nenv[j] = NULL;
    i64 r = S3(SYS_execve, yo, nv, nenv);
    S2(SYS_munmap, nv, tam);
    return r;
}

/* ---------- enlaces simbólicos absolutos ----------
 * El kernel resuelve un enlace absoluto (/usr/bin/cc -> /etc/alternatives/cc) contra la raíz de Android. Si la
 * llamada falla con ENOENT, ENOTDIR o ELOOP, se resuelve la ruta componente a componente con los textos de los
 * enlaces (rutas de Ubuntu) y se reintenta. Solo en ese caso: en el normal no cuesta nada (PRoot resuelve siempre,
 * y por eso un stat le cuesta 88 µs). La memoria se pide con mmap: el manejador puede ir en pilas de 16 KB. */
struct trabajo { char ruta[RUTA], hecho[RUTA], t[RUTA], dest[RUTA], nuevo[RUTA], real[RUTA]; };
static struct trabajo *pide(void) {
    i64 m = S6(SYS_mmap, 0, sizeof(struct trabajo), 3, 0x22, -1, 0);
    return (m < 0 && m > -4096) ? NULL : (struct trabajo *)m;
}
static void suelta(struct trabajo *w) { if (w) S2(SYS_munmap, w, sizeof *w); }
static int reintentable(i64 r) { return r == -2 /* ENOENT */ || r == -20 /* ENOTDIR */ || r == -40 /* ELOOP */; }
static u64 cpy(char *d, const char *s) { u64 l = slen(s); memcpy(d, s, l + 1); return l; }

/* Ruta de Ubuntu sin enlaces en w->ruta (el último, solo si seguir). Devuelve 0 si no se pudo. */
static int canoniza(const char *entrada, int seguir, struct trabajo *w) {
    if (slen(entrada) >= RUTA) return 0;
    if (entrada[0] != '/') { /* relativa: al directorio actual, en ruta de Ubuntu */
        i64 l = S2(SYS_getcwd, w->t, RUTA); if (l <= 0) return 0;
        l = destraduce(w->t, l - 1); if ((u64)l + 2 + slen(entrada) >= RUTA) return 0;
        w->t[l] = '/'; cpy(w->t + l + 1, entrada); cpy(w->ruta, w->t);
    } else cpy(w->ruta, entrada);
    for (int vueltas = 0; vueltas < 40; vueltas++) {
        u64 k = 0; w->hecho[0] = 0; const char *s = w->ruta; int cambio = 0;
        while (*s) {
            while (*s == '/') s++;
            const char *c = s; while (*s && *s != '/') s++;
            u64 l = (u64)(s - c);
            if (l == 0 || (l == 1 && c[0] == '.')) continue;
            if (l == 2 && c[0] == '.' && c[1] == '.') { while (k > 0 && w->hecho[k] != '/') k--; w->hecho[k] = 0; continue; }
            if (k + l + 2 >= RUTA) return 0;
            w->hecho[k] = '/'; memcpy(w->hecho + k + 1, c, l); w->hecho[k + 1 + l] = 0;
            /* La raíz del sistema vista desde Android: es «/». Los enlaces de PRoot --link2symlink (los enlaces duros
             * de apt: perl, bzip2, locales) apuntan ahí: X -> ../../data/data/<app>/files/rootfs/usr/bin/.l2s.X0001
             * -> ...0002. Sin esto, el siguiente salto relativo se resolvía desde la ruta de Android y no existía. */
            if (destraduce(w->hecho, (i64)(k + 1 + l)) == 1) { k = 0; w->hecho[0] = 0; continue; }
            const char *resto = s; while (*resto == '/') resto++;
            if (*resto || seguir) { /* el último componente solo se sigue si se pide */
                i64 n = S4(SYS_readlinkat, -100, traduce(w->hecho, w->t), w->dest, RUTA - 1);
                if (n > 0) { /* enlace: destino + lo que falta, y otra vuelta */
                    w->dest[n] = 0; u64 m = 0;
                    if (w->dest[0] != '/') { memcpy(w->nuevo, w->hecho, k); m = k; w->nuevo[m++] = '/'; }
                    if (m + (u64)n + slen(s) + 1 >= RUTA) return 0;
                    memcpy(w->nuevo + m, w->dest, (u64)n); m += (u64)n; cpy(w->nuevo + m, s);
                    cpy(w->ruta, w->nuevo); cambio = 1; break;
                }
            }
            k += 1 + l;
        }
        if (!cambio) { if (k == 0) cpy(w->ruta, "/"); else cpy(w->ruta, w->hecho); return 1; }
    }
    return 0;
}
/* Ruta real (de Android) de la versión resuelta, o NULL si no hay nada que reintentar. */
static const char *resuelta_en(const char *p, int seguir, struct trabajo *w, i64 dirfd) {
    if (!p || !p[0] || !w) return NULL;
    if (p[0] != '/' && dirfd != -100) {
        /* relativa a otro descriptor: su carpeta (de /proc/self/fd/N), en ruta de Ubuntu, más la ruta */
        char *f = w->dest; u64 k = cpy(f, "/proc/self/fd/"); u64 v = (u64)dirfd, d = 1;
        while (v / d >= 10) d *= 10;
        for (; d; d /= 10) f[k++] = (char)('0' + (v / d) % 10);
        f[k] = 0;
        i64 l = S4(SYS_readlinkat, -100, f, w->nuevo, RUTA - 1);
        if (l <= 0) return NULL;
        w->nuevo[l] = 0;
        i64 m = destraduce(w->nuevo, l); /* fuera del sistema (p. ej. /data/...): queda como ruta de Android */
        if (w->nuevo[0] != '/' || (u64)m + 2 + slen(p) >= RUTA) return NULL;
        w->nuevo[m] = '/'; cpy(w->nuevo + m + 1, p);
        if (!canoniza(w->nuevo, seguir, w)) return NULL;
    } else if (!canoniza(p, seguir, w)) return NULL;
    const char *r = traduce(w->ruta, w->real);
    return r == w->ruta ? NULL : r;
}
static const char *resuelta(const char *p, int seguir, struct trabajo *w) { return resuelta_en(p, seguir, w, -100); }
/* ¿Sigue la llamada n el último enlace? (AT_SYMLINK_NOFOLLOW = 0x100, O_NOFOLLOW = 0x8000) */
static int sigue(i64 n, i64 c, i64 d, i64 e) {
    switch (n) {
    case SYS_openat: return !(c & 0x8000);
    case SYS_newfstatat: case SYS_faccessat2: case SYS_utimensat: return !(d & 0x100);
    case SYS_statx: return !(c & 0x100);
    case SYS_fchownat: return !(e & 0x100);
    case SYS_inotify_add_watch: return !(c & 0x02000000);
    case SYS_mkdirat: case SYS_mknodat: case SYS_unlinkat: case SYS_readlinkat:
    case SYS_lgetxattr: case SYS_llistxattr: case SYS_lsetxattr: case SYS_lremovexattr: return 0;
    }
    return 1;
}

/* Enlace duro imposible (Android no deja crearlos a las apps): copiar creando el destino en exclusiva. */
static i64 copia_archivo(const char *de, const char *a) {
    i64 in = S4(SYS_openat, -100, de, 0x80000, 0); if (in < 0) return in;
    i64 out = S4(SYS_openat, -100, a, 0x80000 | 0x41 | 0x80 /* WRONLY|CREAT|EXCL */, 0644);
    if (out < 0) { S1(SYS_close, in); return out; }
    i64 m = S6(SYS_mmap, 0, 65536, 3, 0x22, -1, 0), r = 0;
    if (m < 0 && m > -4096) r = m;
    else { while ((r = S3(SYS_read, in, m, 65536)) > 0) if (S3(SYS_write, out, m, r) != r) { r = -28; break; } S2(SYS_munmap, m, 65536); }
    S1(SYS_close, in); S1(SYS_close, out);
    return r < 0 ? r : 0;
}

/* Cada caso en su propia función (noinline), con solo los búferes que necesita: el manejador puede correr en
 * pilas de señales pequeñas (las de Firefox son de 16 KB, y el kernel ya pone ahí su marco de la señal). */
#define NI __attribute__((noinline))
/* /proc/net/{tcp,tcp6,udp,udp6}: Android no deja leerlas, y sin ellas lsof, ss y netstat no ven nada (el cliente de Steam
 * comprueba con lsof quién se conecta a él). Se rehacen con una copia (pidfd_getfd) de cada conexión de los procesos de la
 * app. Devuelve un archivo en memoria, o el mismo EACCES de Android si no se puede (antes de Android 12). */
struct entrada { u64 ino; i64 sig; u16 largo; u8 tipo; char nombre[]; };
static i64 numero(const char *s) { i64 n = 0; while (*s >= '0' && *s <= '9') n = n * 10 + *s++ - '0'; return *s ? -1 : n; }
static char *hexa(char *o, u64 v, int n) { while (n--) *o++ = "0123456789ABCDEF"[v >> 4 * n & 15]; return o; }
static char *decimal(char *o, u64 v) { char d[20]; int m = 0; do d[m++] = (char)('0' + v % 10); while (v /= 10); while (m) *o++ = d[--m]; return o; }
static char *direccion(char *o, const u8 *s, int v6) { /* como el kernel: palabras de 32 bits en hexadecimal, y el puerto */
    for (int i = 0; i < (v6 ? 4 : 1); i++) o = hexa(o, *(const u32 *)(s + (v6 ? 8 : 4) + 4 * i), 8);
    *o++ = ':'; o = hexa(o, (u64)(s[2] << 8 | s[3]), 4); *o++ = ' '; return o;
}
struct conexion { char procesos[4096], fds[4096]; u64 vistas[1024], n; };
NI static void apunta(i64 sal, i64 s, int udp, int v6, struct conexion *w) {
    u8 aqui[28] __attribute__((aligned(4))) = {0}, alla[28] __attribute__((aligned(4))) = {0}, info[8] = {0};
    u32 v = 0, l = 4; u64 st[16]; char b[256], *o = b;
    if (S5(SYS_getsockopt, s, 1, 39 /* SO_DOMAIN */, &v, &l) || v != (v6 ? 10u : 2u)) return;
    if (S5(SYS_getsockopt, s, 1, 38 /* SO_PROTOCOL */, &v, &l) || v != (udp ? 17u : 6u) || S2(SYS_fstat, s, st)) return;
    for (u64 i = 0; i < w->n; i++) if (w->vistas[i] == st[1]) return; /* la misma, heredada por varios procesos */
    if (w->n < 1024) w->vistas[w->n++] = st[1]; /* ponytail: de la 1025 en adelante puede salir repetida */
    l = 28; S3(SYS_getsockname, s, aqui, &l); l = 28; i64 sin = S3(SYS_getpeername, s, alla, &l);
    l = 8; info[0] = sin ? 7 : 1; if (!udp) S5(SYS_getsockopt, s, 6, 11 /* TCP_INFO */, info, &l);
    o += cpy(o, "   "); o = decimal(o, w->n - 1); o += cpy(o, ": "); o = direccion(o, aqui, v6); o = direccion(o, alla, v6);
    o = hexa(o, info[0], 2); o += cpy(o, " 00000000:00000000 00:00000000 00000000 "); o = decimal(o, (u64)S0(SYS_getuid));
    o += cpy(o, " 0 "); o = decimal(o, st[1]); o += cpy(o, " 1 0000000000000000 20 4 30 10 -1\n");
    S3(SYS_write, sal, b, o - b);
}
NI static i64 conexiones(const char *p, i64 banderas) { /* p: lo que sigue a /proc/net/ */
    int udp = prefijo(p, "udp"), v6 = p[0] && p[1] && p[2] && p[3] == '6';
    if ((!udp && !prefijo(p, "tcp")) || p[3 + v6]) return -13;
    u64 m = BIT_SIGSYS; S4(SYS_rt_sigprocmask, 1 /* UNBLOCK */, &m, 0, 8); /* si Android la bloquea: ENOSYS, no morir */
    if (S3(SYS_pidfd_getfd, -1, 0, 0) == -38) return -13;
    struct conexion *w = (struct conexion *)S6(SYS_mmap, 0, sizeof *w, 3, 0x22, -1, 0); if (error_mmap((i64)w)) return (i64)w;
    i64 proc = S4(SYS_openat, -100, "/proc", 0x84000 /* DIRECTORY|CLOEXEC */, 0), n, k;
    i64 sal = S2(SYS_memfd_create, "net", banderas & 0x80000 ? 1 : 0);
    const char *t = v6 ? "  sl  local_address                         remote_address                        st" : "  sl  local_address rem_address   st";
    S3(SYS_write, sal, t, slen(t)); t = " tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode"; S3(SYS_write, sal, t, slen(t));
    t = udp ? " ref pointer drops\n" : "\n"; S3(SYS_write, sal, t, slen(t));
    while (sal >= 0 && (n = S3(SYS_getdents64, proc, w->procesos, sizeof w->procesos)) > 0)
        for (char *q = w->procesos; q < w->procesos + n; q += ((struct entrada *)q)->largo) {
            const char *pid = ((struct entrada *)q)->nombre; char r[40], e[8]; if (numero(pid) <= 0) continue;
            cpy(r + cpy(r, pid), "/fd");
            i64 pf = S2(SYS_pidfd_open, numero(pid), 0), dir = S4(SYS_openat, proc, r, 0x84000, 0);
            while (pf >= 0 && dir >= 0 && (k = S3(SYS_getdents64, dir, w->fds, sizeof w->fds)) > 0)
                for (char *x = w->fds; x < w->fds + k; x += ((struct entrada *)x)->largo) {
                    const char *fd = ((struct entrada *)x)->nombre;
                    if (S4(SYS_readlinkat, dir, fd, e, 8) != 8 || !prefijo(e, "socket:[")) continue;
                    i64 s = S3(SYS_pidfd_getfd, pf, numero(fd), 0); if (s < 0) continue;
                    apunta(sal, s, udp, v6, w); S1(SYS_close, s);
                }
            if (dir >= 0) S1(SYS_close, dir);
            if (pf >= 0) S1(SYS_close, pf);
        }
    if (proc >= 0) S1(SYS_close, proc);
    S2(SYS_munmap, w, sizeof *w); if (sal >= 0) S3(SYS_lseek, sal, 0, 0);
    return sal;
}
NI static i64 ruta2(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) { /* (dirfd, ruta, ...) */
    char t[RUTA]; const char *p = traduce((const char *)b, t); i64 r = sc(n, a, (i64)p, c, d, e, f);
    if (r == -13 /* EACCES */ && n == SYS_openat && prefijo(p, "/proc/net/")) return conexiones(p + 10, c);
    if (reintentable(r)) {
        struct trabajo *w = pide(); const char *q = resuelta_en((const char *)b, sigue(n, c, d, e), w, a);
        if (q) r = sc(n, a, (i64)q, c, d, e, f);
        suelta(w);
    }
    return r;
}
NI static i64 ruta1(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) { /* (ruta, ...) */
    char t[RUTA]; i64 r = sc(n, (i64)traduce((const char *)a, t), b, c, d, e, f);
    if (reintentable(r)) {
        struct trabajo *w = pide(); const char *q = resuelta((const char *)a, sigue(n, c, d, e), w);
        if (q) r = sc(n, (i64)q, b, c, d, e, f);
        suelta(w);
    }
    return r;
}
NI static i64 dos_rutas(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) { /* (dirfd, ruta, dirfd, ruta, ...) */
    char t1[RUTA], t2[RUTA];
    const char *p1 = traduce((const char *)b, t1), *p2 = traduce((const char *)d, t2);
    i64 r = sc(n, a, (i64)p1, c, (i64)p2, e, f);
    if (reintentable(r)) { /* ninguna sigue el último enlace, salvo linkat con AT_SYMLINK_FOLLOW (0x400) */
        struct trabajo *w = pide(); const char *q;
        if ((q = resuelta_en((const char *)b, n == SYS_linkat && (e & 0x400), w, a))) { cpy(t1, q); p1 = t1; }
        if ((q = resuelta_en((const char *)d, 0, w, c))) { cpy(t2, q); p2 = t2; }
        suelta(w);
        r = sc(n, a, (i64)p1, c, (i64)p2, e, f);
    }
    if (n == SYS_linkat && (r == -1 || r == -13)) /* EPERM/EACCES: Android no deja crear enlaces duros */
        r = copia_archivo(p1, p2);
    return r;
}
NI static i64 enlace(i64 a, i64 b, i64 c) { /* symlinkat: el destino es texto de Ubuntu y se guarda tal cual */
    char t[RUTA]; i64 r = S3(SYS_symlinkat, a, b, traduce((const char *)c, t));
    if (reintentable(r)) {
        struct trabajo *w = pide(); const char *q = resuelta_en((const char *)c, 0, w, b);
        if (q) r = S3(SYS_symlinkat, a, b, q);
        suelta(w);
    }
    return r;
}
/* ¿p es /proc/self/exe o /proc/<nuestro pid>/exe? El de verdad es este binario, no el programa. */
static int es_mi_exe(const char *p) {
    if (!p || !prefijo(p, "/proc/")) return 0;
    if (igual(p, "/proc/self/exe") || igual(p, "/proc/thread-self/exe")) return 1;
    i64 pid = S0(172 /* getpid */); char n[32]; int k = 0; char d[20]; int m = 0;
    do { d[m++] = (char)('0' + pid % 10); pid /= 10; } while (pid);
    memcpy(n, "/proc/", 6); k = 6; while (m) n[k++] = d[--m]; memcpy(n + k, "/exe", 5);
    return igual(p, n);
}
NI static i64 leeenlace(i64 a, i64 b, i64 c, i64 d) {
    const char *p = (const char *)b;
    if (p && es_mi_exe(p)) { /* también /proc/<pid>/exe: lo que lee realpath("/proc/self/exe") (Wine) */
        u64 l = slen(exe); if (l > (u64)d) l = (u64)d; memcpy((void *)c, exe, l); return (i64)l;
    }
    char t[RUTA], o[RUTA];
    i64 r = S4(SYS_readlinkat, a, traduce(p, t), o, sizeof o - 1);
    if (reintentable(r)) {
        struct trabajo *w = pide(); const char *q = resuelta_en(p, 0, w, a);
        if (q) r = S4(SYS_readlinkat, a, q, o, sizeof o - 1);
        suelta(w);
    }
    if (r > 0) { o[r] = 0; r = destraduce(o, r); if (r > d) r = d; memcpy((void *)c, o, (u64)r); }
    return r;
}
NI static i64 dircwd(i64 a, i64 b) {
    char t[RUTA]; i64 r = S2(SYS_getcwd, t, sizeof t);
    if (r > 0) { i64 l = destraduce(t, r - 1) + 1; if (l > b) return -34 /* ERANGE */; memcpy((void *)a, t, (u64)l); r = l; }
    return r;
}
NI static i64 socket_unix(i64 n, i64 a, i64 b, i64 c) { /* bind/connect con ruta (no abstracto): traducida */
    if (b && c > 2 && *(const u16 *)b == 1 /* AF_UNIX */ && ((const char *)b)[2] == '/') {
        char t[RUTA]; u8 sa[2 + 108]; const char *p = traduce((const char *)b + 2, t); u64 l = slen(p);
        if (l >= 108) return -36; /* ENAMETOOLONG */
        sa[0] = 1; sa[1] = 0; memcpy(sa + 2, p, l + 1);
        return S3(n, a, sa, 2 + l + 1);
    }
    return S3(n, a, b, c);
}
/* mprotect con PROT_EXEC. SELinux no deja a las apps ejecutar páginas de un archivo ya modificadas en memoria
 * (execmod), que es lo que hace Wine al reubicar un .exe o .dll; la memoria anónima sí (la usan los JIT). Si lo niega,
 * se cambian por una copia anónima. ponytail: copia el rango entero; por páginas si la memoria llega a apretar. */
NI static i64 hazejecutable(i64 a, i64 n, i64 prot) {
    i64 r = S3(SYS_mprotect, a, n, prot);
    if (r != -13 /* EACCES */ || S3(SYS_mprotect, a, n, 1)) return r;
    /* RWX desde el principio: con RW el kernel la une a la pila si queda al lado, y negaría «execstack» */
    u64 l = SUBE((u64)n); i64 m = S6(SYS_mmap, 0, l, 7, 0x22, -1, 0);
    if (error_mmap(m)) return r;
    for (u64 i = 0; i < l / 8; i++) ((u64 *)m)[i] = ((const u64 *)a)[i];
    i64 q = S3(SYS_mprotect, m, l, prot);
    if (!q) q = S5(216 /* mremap */, m, l, l, 3 /* MAYMOVE|FIXED */, a);
    if (q < 0 && q > -4096) { S2(SYS_munmap, m, l); return r; }
    return 0;
}
NI static i64 ejecuta(i64 a, i64 b, i64 c) { /* si no existe o no es ejecutable, el error al programa (execvp prueba el resto del PATH) */
    char t[RUTA]; const char *prog = (const char *)a;
    /* Chromium (VS Code, Electron) lanza sus procesos auxiliares ejecutando /proc/self/exe: es el programa, no
     * este traductor (que se cargaba a sí mismo con los argumentos equivocados). */
    if (es_mi_exe(prog)) prog = exe;
    i64 r = S4(SYS_faccessat, -100, traduce(prog, t), 1 /* X_OK */, 0);
    struct trabajo *w = NULL;
    if (reintentable(r) && (w = pide()) && resuelta(prog, 1, w)) { /* el traductor nuevo recibe la ruta resuelta */
        r = S4(SYS_faccessat, -100, w->real, 1, 0);
        if (r == 0) prog = w->ruta;
    }
    /* sudo: el traductor en modo cliente le pide la orden al servidor (que la ejecuta con PRoot) */
    if (r == 0) r = reejecuta(prog, (char *const *)b, (char *const *)c, igual(prog, SUDO) ? "s" : "0");
    suelta(w);
    return r;
}

static void manejador(int sig, struct sinfo *si, struct uctx *uc) {
    (void)sig;
    u64 *r = uc->mc.regs;
    i64 n = si->sysno, a = (i64)r[0], b = (i64)r[1], c = (i64)r[2], d = (i64)r[3], e = (i64)r[4], f = (i64)r[5];
    i64 res;
    switch (n) {
    case SYS_openat: case SYS_newfstatat: case SYS_faccessat: case SYS_faccessat2: case SYS_mkdirat:
    case SYS_mknodat: case SYS_unlinkat: case SYS_fchmodat: case SYS_fchownat: case SYS_utimensat: case SYS_statx:
    case SYS_inotify_add_watch:
        res = ruta2(n, a, b, c, d, e, f); break;
    case SYS_chdir: case SYS_truncate: case SYS_statfs: case SYS_getxattr: case SYS_lgetxattr: case SYS_listxattr:
    case SYS_llistxattr: case SYS_setxattr: case SYS_lsetxattr: case SYS_removexattr: case SYS_lremovexattr:
        res = ruta1(n, a, b, c, d, e, f); break;
    case SYS_renameat: case SYS_renameat2: case SYS_linkat: res = dos_rutas(n, a, b, c, d, e, f); break;
    case SYS_symlinkat: res = enlace(a, b, c); break;
    case SYS_readlinkat: res = leeenlace(a, b, c, d); break;
    case SYS_getcwd: res = dircwd(a, b); break;
    case SYS_bind: case SYS_connect: res = socket_unix(n, a, b, c); break;
    case SYS_execve: res = ejecuta(a, b, c); break;
    case SYS_execveat: res = -38; break; /* ENOSYS: fexecve, poco usado */
    case SYS_openat2: res = -38; break;  /* ENOSYS: gnulib vuelve a openat */
    /* clone3 con CLONE_CLEAR_SIGHAND (posix_spawn de glibc) quitaría nuestro manejador en el hijo, y su primera
     * trampa lo mataría. No se puede repetir desde aquí (el hijo arrancaría en esta pila): con ENOSYS, glibc usa
     * clone y reinicia los manejadores con sigaction, que sí interceptamos. */
    case SYS_clone3: res = -38; break;
    /* que el programa no bloquee SIGSYS (el kernel lo mataría en la siguiente trampa) ni lo reemplace */
    /* Se cambia la máscara guardada, que es la que el kernel repone al volver: la llamada, hecha desde aquí, se
     * perdía (y la máscara anterior salía con SIGSYS bloqueada). */
    case SYS_rt_sigprocmask: {
        u64 antes = uc->mask & ~BIT_SIGSYS, m = b ? *(const u64 *)b : 0;
        if (d != 8 || (b && (u64)a > 2)) { res = -22; break; } /* EINVAL */
        if (b) uc->mask = (a == 0 ? antes | m : a == 1 ? antes & ~m : m) & ~BIT_SIGSYS;
        if (c) *(u64 *)c = antes;
        res = 0; break;
    }
    case SYS_rt_sigaction:
        if (a == SIGSYS) { if (c) memset((void *)c, 0, sizeof(struct ksa)); res = 0; break; }
        if (b) { struct ksa k = *(const struct ksa *)b; k.mask &= ~BIT_SIGSYS; res = sc(n, a, (i64)&k, c, d, 0, 0); }
        else res = sc(n, a, b, c, d, 0, 0);
        break;
    /* bloqueadas por el filtro de Android: emular */
    /* glibc guarda la lista a la misma distancia del TPIDR_EL0 en todos los hilos: basta anotarla una vez. El cliente de
     * Steam la pide para sus cerrojos compartidos y se cierra si no la recibe.
     * ponytail: nadie suelta los cerrojos de un proceso que muere (lo haría el kernel); por eso set sigue dando ENOSYS */
    case SYS_set_robust_list: robusta = a - hilo_tp(); res = -38; break;
    case SYS_get_robust_list:
        if (!robusta || (a && a != S0(SYS_gettid))) { res = -38; break; }
        *(i64 *)b = hilo_tp() + robusta; *(u64 *)c = 24; res = 0; break;
    case SYS_rseq:
    case SYS_io_uring_setup: case SYS_io_uring_enter: case SYS_io_uring_register:
    case SYS_keyctl: case SYS_add_key: case SYS_kcmp: case SYS_fanotify_init: case SYS_name_to_handle_at:
    case SYS_syslog: case SYS_acct:
        res = -38; break;
    case SYS_mount: case SYS_chroot: res = -1; break; /* EPERM */
    case SYS_setuid: case SYS_setgid: case SYS_setreuid: case SYS_setregid: case SYS_setresgid:
    case SYS_setfsuid: case SYS_setfsgid: case SYS_setgroups:
        res = credencial(n, a, b, c); break;
    case SYS_accept: res = S4(SYS_accept4, a, b, c, 0); break;
    case SYS_mprotect: res = hazejecutable(a, b, c); break;
    default: res = -38; break;
    }
    r[0] = (u64)res;
}

/* ---------- filtro seccomp ---------- */
struct sock_filter { u16 code; u8 jt, jf; u32 k; };
struct sock_fprog { u16 len; struct sock_filter *filter; };
#define LDW(off) { 0x20, 0, 0, (off) }           /* BPF_LD|BPF_W|BPF_ABS */
#define JEQ(k, t, f) { 0x15, (t), (f), (k) }      /* BPF_JMP|BPF_JEQ|BPF_K */
#define RET(k) { 0x06, 0, 0, (k) }                /* BPF_RET|BPF_K */
#define RET_ALLOW 0x7fff0000u
#define RET_TRAP 0x00030000u
static const u16 atrapar[] = {
    SYS_openat, SYS_newfstatat, SYS_faccessat, SYS_faccessat2, SYS_mkdirat, SYS_mknodat, SYS_unlinkat, SYS_fchmodat,
    SYS_fchownat, SYS_utimensat, SYS_statx, SYS_readlinkat, SYS_chdir, SYS_truncate, SYS_statfs, SYS_getxattr,
    SYS_lgetxattr, SYS_listxattr, SYS_llistxattr, SYS_setxattr, SYS_lsetxattr, SYS_removexattr, SYS_lremovexattr,
    SYS_inotify_add_watch, SYS_renameat, SYS_renameat2, SYS_linkat, SYS_symlinkat, SYS_getcwd, SYS_bind, SYS_connect,
    SYS_execve, SYS_execveat, SYS_openat2, SYS_rt_sigprocmask, SYS_rt_sigaction, SYS_clone3,
};
static void instala_filtro(void) {
    enum { N = sizeof atrapar / sizeof *atrapar };
    struct sock_filter f[N + 12]; u32 i = 0;
    /* Desde este binario (0x66_0000_0000 + menos de 1 MB): permitir. Solo ese MB, no los 4 GB de 0x66_xxxx_xxxx:
     * Firefox reserva regiones enormes y algo suyo caía ahí, sus llamadas pasaban sin atrapar (y bloqueaba SIGSYS). */
    f[i++] = (struct sock_filter)LDW(12);         /* instruction_pointer, mitad alta (offset 8 + 4) */
    f[i++] = (struct sock_filter)JEQ(0x66, 0, 3);
    f[i++] = (struct sock_filter)LDW(8);          /* mitad baja */
    f[i++] = (struct sock_filter){ 0x35, 1, 0, 0x100000 }; /* BPF_JGE: fuera del primer MB -> a las reglas */
    f[i++] = (struct sock_filter)RET(RET_ALLOW);
    f[i++] = (struct sock_filter)LDW(0);          /* nr */
    f[i++] = (struct sock_filter)JEQ(SYS_mprotect, 0, 4); /* solo si pide PROT_EXEC (3.er argumento) */
    f[i++] = (struct sock_filter)LDW(32);
    f[i++] = (struct sock_filter){ 0x45, 1, 0, 4 };        /* BPF_JSET */
    f[i++] = (struct sock_filter)RET(RET_ALLOW);
    f[i++] = (struct sock_filter)RET(RET_TRAP);
    for (u32 j = 0; j < N; j++) f[i++] = (struct sock_filter)JEQ(atrapar[j], (u8)(N - j), 0);
    f[i++] = (struct sock_filter)RET(RET_ALLOW);
    f[i++] = (struct sock_filter)RET(RET_TRAP);
    struct sock_fprog p = { (u16)i, f };
    if (S5(SYS_prctl, 38 /* PR_SET_NO_NEW_PRIVS */, 1, 0, 0, 0)) muere("no_new_privs");
    if (S3(SYS_seccomp, 1 /* SECCOMP_SET_MODE_FILTER */, 0, &p)) muere("no se pudo instalar el filtro seccomp");
}

/* ---------- cargador ELF ---------- */
struct ehdr { u8 ident[16]; u16 type, machine; u32 version; u64 entry, phoff, shoff; u32 flags; u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx; };
struct phdr { u32 type, flags; u64 offset, vaddr, paddr, filesz, memsz, align; };
#define PT_LOAD 1
#define PT_INTERP 3
#define PT_PHDR 6

/* Abrir una ruta de Ubuntu para leer (el programa, su ld.so, un script), resolviendo enlaces absolutos si hace falta. */
static i64 abre(const char *ruta, char *t) {
    i64 fd = S4(SYS_openat, -100, traduce(ruta, t), 0x80000 /* O_RDONLY|O_CLOEXEC */, 0);
    if (reintentable(fd)) {
        struct trabajo *w = pide(); const char *q = resuelta(ruta, 1, w);
        if (q) fd = S4(SYS_openat, -100, q, 0x80000, 0);
        suelta(w);
    }
    return fd;
}

struct cargado { u64 base, entry, phdr; u16 phnum; char interp[RUTA]; };

static void carga(const char *ruta, struct cargado *c) {
    char t[RUTA];
    i64 fd = abre(ruta, t);
    if (fd < 0) muere_en(ruta, ": no se puede abrir");
    struct ehdr eh; struct phdr ph[32];
    if (S4(SYS_pread64, fd, &eh, sizeof eh, 0) != sizeof eh || eh.ident[0] != 0x7f || eh.ident[1] != 'E' || eh.machine != 183)
        muere_en(ruta, ": no es un ELF de arm64");
    if (eh.phnum > 32 || S4(SYS_pread64, fd, ph, (u64)eh.phnum * sizeof *ph, eh.phoff) != (i64)(eh.phnum * sizeof *ph))
        muere("cabeceras ELF ilegibles");
    u64 lo = ~0ul, hi = 0; c->interp[0] = 0; c->phdr = 0;
    for (int i = 0; i < eh.phnum; i++) {
        if (ph[i].type == PT_LOAD) { if (BAJA(ph[i].vaddr) < lo) lo = BAJA(ph[i].vaddr); if (ph[i].vaddr + ph[i].memsz > hi) hi = ph[i].vaddr + ph[i].memsz; }
        if (ph[i].type == PT_INTERP && ph[i].filesz < RUTA) { S4(SYS_pread64, fd, c->interp, ph[i].filesz, ph[i].offset); c->interp[ph[i].filesz] = 0; }
        if (ph[i].type == PT_PHDR) c->phdr = ph[i].vaddr;
    }
    u64 tam = SUBE(hi) - lo, base = 0;
    if (eh.type == 3 /* ET_DYN */) {
        i64 m = S6(SYS_mmap, 0, tam, 0, 0x22 | 0x4000 /* PRIVATE|ANON|NORESERVE */, -1, 0);
        if (error_mmap(m)) muere("sin memoria para el programa");
        base = (u64)m - lo;
    }
    for (int i = 0; i < eh.phnum; i++) {
        if (ph[i].type != PT_LOAD) continue;
        int prot = (ph[i].flags & 4 ? 1 : 0) | (ph[i].flags & 2 ? 2 : 0) | (ph[i].flags & 1 ? 4 : 0);
        u64 va = base + ph[i].vaddr, ini = BAJA(va), off = BAJA(ph[i].offset);
        u64 finarch = va + ph[i].filesz, finmem = va + ph[i].memsz;
        if (ph[i].filesz) {
            i64 m = S6(SYS_mmap, ini, SUBE(finarch) - ini, prot | 2, 0x12 /* PRIVATE|FIXED */, fd, off);
            if (error_mmap(m)) muere("no se pudo mapear el programa");
        }
        if (finmem > finarch) { /* .bss: poner a cero el resto de la página y mapear páginas nuevas */
            u64 p = SUBE(finarch);
            if (ph[i].filesz && p > finarch) memset((void *)finarch, 0, p - finarch);
            if (SUBE(finmem) > p) {
                i64 m = S6(SYS_mmap, p, SUBE(finmem) - p, prot | 2, 0x32 /* PRIVATE|FIXED|ANON */, -1, 0);
                if (error_mmap(m)) muere("no se pudo mapear .bss");
            }
        }
        if (!(prot & 2)) S3(SYS_mprotect, ini, SUBE(finmem) - ini, prot);
    }
    S1(SYS_close, fd);
    c->base = base; c->entry = base + eh.entry; c->phnum = eh.phnum;
    c->phdr = c->phdr ? base + c->phdr : base + lo + eh.phoff; /* sin PT_PHDR: suele estar en el primer segmento */
}

/* ---------- arranque ---------- */
enum { AT_NULL = 0, AT_PHDR = 3, AT_PHENT = 4, AT_PHNUM = 5, AT_PAGESZ = 6, AT_BASE = 7, AT_FLAGS = 8, AT_ENTRY = 9,
       AT_UID = 11, AT_EUID = 12, AT_GID = 13, AT_EGID = 14, AT_PLATFORM = 15, AT_HWCAP = 16, AT_CLKTCK = 17,
       AT_SECURE = 23, AT_RANDOM = 25, AT_HWCAP2 = 26, AT_EXECFN = 31, AT_SYSINFO_EHDR = 33, AT_MINSIGSTKSZ = 51 };

__attribute__((noreturn)) static void salta(u64 sp, u64 entry) {
    __asm__ volatile("mov sp, %0\n mov x0, xzr\n mov x1, xzr\n mov x2, xzr\n mov x3, xzr\n br %1\n"
                     :: "r"(sp), "r"(entry) : "memory");
    __builtin_unreachable();
}

static void copia(char *d, const char *s) { u64 l = slen(s); if (l >= RUTA) muere("ruta demasiado larga"); memcpy(d, s, l + 1); }

/* ¿Script con #!? Devuelve el intérprete y su argumento opcional. */
static int shebang(const char *ruta, char *interp, char *arg) {
    char t[RUTA], b[256];
    i64 fd = abre(ruta, t);
    if (fd < 0) return 0;
    i64 n = S4(SYS_pread64, fd, b, sizeof b - 1, 0); S1(SYS_close, fd);
    if (n < 3 || b[0] != '#' || b[1] != '!') return 0;
    b[n] = 0; char *p = b + 2; while (*p == ' ' || *p == '\t') p++;
    char *i = p; while (*p && *p != ' ' && *p != '\t' && *p != '\n') p++;
    char fin = *p; *p = 0; copia(interp, i); arg[0] = 0;
    if (fin == ' ' || fin == '\t') {
        p++; while (*p == ' ' || *p == '\t') p++;
        char *a = p; while (*p && *p != '\n') p++;
        while (p > a && (p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\r')) p--;
        *p = 0; copia(arg, a);
    }
    return 1;
}

/* ---------- sudo ----------
 * Dentro de la sesión no hay root, y PRoot (un programa de Android) no puede correr bajo nuestro filtro, que no se
 * quita y lo heredaría sin manejador. Así que, antes de instalar el filtro, se arranca un servidor sin él: escucha en
 * <files>/sudo.sock. `sudo` es este binario en modo cliente: le manda sus descriptores 0, 1 y 2 (SCM_RIGHTS), el
 * directorio y la orden; el servidor la ejecuta con PRoot (la orden y su entorno están en <files>/sudo-proot, que
 * escribe la app: variables, una cadena vacía y los argumentos, separados por \0) y devuelve el código de salida. */
struct iov { void *base; u64 len; };
struct msg { void *name; u32 namelen; u32 pad; struct iov *iov; u64 iovlen; void *control; u64 controllen; int flags; int pad2; };
struct sun { u16 familia; char ruta[108]; };
#define CTL 32 /* CMSG_SPACE(3 enteros) */

static int dir_sock(struct sun *a) {
    u64 l = slen(sock); if (l >= sizeof a->ruta) return 0;
    a->familia = 1; memcpy(a->ruta, sock, l + 1); return (int)(2 + l + 1);
}

/* Un pedido: ejecutar la orden con PRoot con los descriptores recibidos y responder con el código de salida. */
static void atiende(i64 c) {
    i64 m = S6(SYS_mmap, 0, 1 << 17, 3, 0x22, -1, 0); if (m < 0 && m > -4096) return;
    char *buf = (char *)m, *cfg = buf + 65536; u8 ctl[CTL];
    struct iov v = { buf, 65535 }; struct msg h = { 0, 0, 0, &v, 1, ctl, CTL, 0, 0 };
    i64 n = S3(SYS_recvmsg, c, &h, 0x40000000 /* MSG_CMSG_CLOEXEC */);
    int *fds = (int *)(ctl + 16);
    if (n < 4 || h.controllen < 28) return;
    buf[n] = 0;
    i64 fc = S4(SYS_openat, -100, conf, 0x80000, 0); i64 nc = fc >= 0 ? S3(SYS_read, fc, cfg, 65535) : -1;
    if (fc >= 0) S1(SYS_close, fc);
    if (nc <= 0) { S3(SYS_write, fds[2], "sudo: falta la configuración de PRoot\n", 39); return; }
    cfg[nc] = 0; cfg[nc + 1] = 0;
    /* entorno y argumentos de PRoot, luego -w <directorio> env -i ... <orden> */
    char *ev[64], *av[512]; int ne = 0, na = 0; char *p = cfg;
    while (*p && ne < 63) { ev[ne++] = p; p += slen(p) + 1; } ev[ne] = NULL; p++;
    while (p < cfg + nc && *p && na < 400) { av[na++] = p; p += slen(p) + 1; }
    u32 argc = *(u32 *)buf; char *q = buf + 4;
    av[na++] = "-w"; av[na++] = q; q += slen(q) + 1;
    static char *fijo[] = { "/usr/bin/env", "-i", "HOME=/root", "TERM=xterm-256color", "LANG=C.UTF-8", "DISPLAY=:0",
                            "PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin" };
    for (u32 i = 0; i < sizeof fijo / sizeof *fijo; i++) av[na++] = fijo[i];
    for (u32 i = 0; i < argc && na < 510 && q < buf + n; i++) { av[na++] = q; q += slen(q) + 1; }
    av[na] = NULL;
    i64 pid = S5(SYS_clone, 17 /* SIGCHLD */, 0, 0, 0, 0);
    if (pid == 0) {
        S3(SYS_dup3, fds[0], 0, 0); S3(SYS_dup3, fds[1], 1, 0); S3(SYS_dup3, fds[2], 2, 0);
        S3(SYS_execve, av[0], av, ev);
        escribe("sudo: no se pudo lanzar PRoot\n"); S1(SYS_exit, 127);
    }
    int st = 0; if (pid > 0) S4(SYS_wait4, pid, &st, 0, 0);
    int cod = (st & 0x7f) ? 128 + (st & 0x7f) : (st >> 8) & 0xff;
    S3(SYS_write, c, &cod, 4);
}

static void servidor(void) {
    i64 p = S5(SYS_clone, 17, 0, 0, 0, 0);
    if (p != 0) { if (p > 0) S4(SYS_wait4, p, 0, 0, 0); return; } /* el lanzador sigue; el hijo crea el servidor y sale */
    S0(SYS_setsid);
    if (S5(SYS_clone, 17, 0, 0, 0, 0) != 0) S1(SYS_exit, 0);
    struct sun a; int la = dir_sock(&a); if (!la) S1(SYS_exit, 1);
    S3(SYS_unlinkat, -100, sock, 0);
    i64 s = S3(SYS_socket, 1 /* AF_UNIX */, 1 | 0x80000 /* STREAM|CLOEXEC */, 0);
    if (s < 0 || S3(SYS_bind, s, &a, la) || S2(SYS_listen, s, 8)) S1(SYS_exit, 1);
    for (;;) {
        while (S4(SYS_wait4, -1, 0, 1 /* WNOHANG */, 0) > 0) {}
        i64 c = S4(SYS_accept4, s, 0, 0, 0x80000);
        if (c < 0) continue;
        if (S5(SYS_clone, 17, 0, 0, 0, 0) == 0) { S1(SYS_close, s); atiende(c); S1(SYS_exit, 0); }
        S1(SYS_close, c);
    }
}

static void cliente(char **args, i64 n) {
    while (n > 0 && args[0][0] == '-') { /* opciones de sudo: se ignoran */
        if (igual(args[0], "--")) { args++; n--; break; }
        int con_valor = 0; /* -u, -g, -C... llevan un valor detrás */
        if (args[0][2] == 0) for (const char *o = "ugCDhprtUT"; *o; o++) if (args[0][1] == *o) con_valor = 1;
        args += con_valor ? 2 : 1; n -= con_valor ? 2 : 1;
    }
    if (n <= 0) muere("uso: sudo <orden>");
    i64 m = S6(SYS_mmap, 0, 65536, 3, 0x22, -1, 0); if (m < 0 && m > -4096) muere("sin memoria");
    char *buf = (char *)m; u64 k = 4; *(u32 *)buf = (u32)n;
    i64 l = S2(SYS_getcwd, buf + k, 4096); if (l <= 0) { buf[k] = '/'; buf[k + 1] = 0; l = 2; }
    else l = destraduce(buf + k, l - 1) + 1;
    k += (u64)l;
    for (i64 i = 0; i < n; i++) { u64 al = slen(args[i]) + 1; if (k + al >= 65536) muere("sudo: orden demasiado larga"); memcpy(buf + k, args[i], al); k += al; }
    struct sun a; int la = dir_sock(&a);
    i64 s = S3(SYS_socket, 1, 1 | 0x80000, 0);
    if (s < 0 || !la || S3(SYS_connect, s, &a, la)) muere("sudo: el servicio no está en marcha (reinicia el escritorio)");
    u8 ctl[CTL] = {0}; *(u64 *)ctl = 28; *(int *)(ctl + 8) = 1 /* SOL_SOCKET */; *(int *)(ctl + 12) = 1 /* SCM_RIGHTS */;
    int *fds = (int *)(ctl + 16); fds[0] = 0; fds[1] = 1; fds[2] = 2;
    struct iov v = { buf, k }; struct msg h = { 0, 0, 0, &v, 1, ctl, CTL, 0, 0 };
    if (S3(SYS_sendmsg, s, &h, 0) < 0) muere("sudo: no se pudo enviar la orden");
    int cod = 1; S3(SYS_read, s, &cod, 4);
    S1(SYS_exit_group, cod);
}

__attribute__((used)) void principal(u64 *sp) {
    i64 argc = (i64)sp[0]; char **argv = (char **)(sp + 1); char **envp = argv + argc + 1;
    u64 *aux = (u64 *)envp; while (*aux) aux++; aux++;
    /* Configuración: la primera vez, en los argumentos (<1> <rootfs> <programa> <argv0> args...); tras un execve
     * atrapado, en la variable TRADUCTOR (modorootfsprograma), que se retira: así la línea de órdenes del
     * proceso (ps, top, pkill -f, el nombre de la terminal en VS Code) es exactamente la del programa. */
    char *modo = 0, *prog0 = 0, **pargv = argv + 4; i64 pargc = argc - 4; const char *r0 = 0;
    for (char **e = envp; *e; e++) if (prefijo(*e, "TRADUCTOR=")) {
        char *v = *e + 10; modo = v; while (*v && *v != 0x1f) v++; if (*v) *v++ = 0;
        r0 = v; while (*v && *v != 0x1f) v++; if (*v) *v++ = 0; prog0 = v;
        for (char **f = e; *f; f++) f[0] = f[1]; /* fuera del entorno del programa */
        pargv = argv; pargc = argc; break;
    }
    if (!modo) { if (argc < 5) muere("uso: libtraductor.so <1|0> <rootfs> <programa> <argv0> [args...]"); modo = argv[1]; r0 = argv[2]; prog0 = argv[3]; }
    { const char *f = argv[0]; for (u64 *a = aux; a[0]; a += 2) if (a[0] == AT_EXECFN) f = (const char *)a[1]; copia(yo, f); }
    copia(raiz, r0); nraiz = slen(raiz);
    { u64 k = nraiz; while (k > 0 && raiz[k - 1] != '/') k--; memcpy(shm, raiz, k); memcpy(shm + k, "shm", 4);
      memcpy(sock, raiz, k); memcpy(sock + k, "sudo.sock", 10); memcpy(conf, raiz, k); memcpy(conf + k, "sudo-proot", 11); }
    { /* cómo nombra el kernel la raíz (/data/user/0/x y /data/data/x son la misma carpeta) */
        i64 aqui = S4(SYS_openat, -100, ".", 0x80000 | 0x10000 /* O_DIRECTORY */, 0);
        if (aqui >= 0 && S1(SYS_chdir, raiz) == 0) {
            i64 l = S2(SYS_getcwd, raiz2, sizeof raiz2);
            nraiz2 = l > 1 ? (u64)l - 1 : 0;
            S1(50 /* fchdir */, aqui);
        }
        if (aqui >= 0) S1(SYS_close, aqui);
    }

    /* manejador de SIGSYS (siempre: execve los borra) y filtro (solo la primera vez: se hereda) */
    struct ksa k = { (void *)manejador, SA_SIGINFO | SA_ONSTACK | SA_RESTART, NULL, 0 };
    if (S4(SYS_rt_sigaction, SIGSYS, &k, 0, 8)) muere("sigaction");
    u64 desbloquear = BIT_SIGSYS; S4(SYS_rt_sigprocmask, 1 /* SIG_UNBLOCK */, &desbloquear, 0, 8);
    if (modo[0] == 's') cliente(pargv + 1, pargc - 1);         /* sudo (pargv[0] es «sudo») */
    if (modo[0] == '1') { servidor(); instala_filtro(); }      /* el servidor de sudo, antes del filtro */

    /* programa: scripts con #! pasan por su intérprete */
    char interp[RUTA], arg[RUTA], prog[RUTA];
    char **resto = pargv; i64 nresto = pargc; /* argv0 y los argumentos */
    copia(prog, prog0);
    char *extra[3]; int nextra = 0;
    if (shebang(prog, interp, arg)) { /* intérprete [argumento] script args... (el argv0 del script se descarta) */
        extra[nextra++] = interp; if (arg[0]) extra[nextra++] = arg; extra[nextra++] = prog0;
        copia(prog, interp); resto++; nresto--;
    }
    { struct trabajo *w = pide(); if (w && canoniza(prog, 1, w)) copia(exe, w->ruta); else copia(exe, prog); suelta(w); }
    { const char *b = prog; for (const char *q = prog; *q; q++) if (*q == '/') b = q + 1; S2(SYS_prctl, 15 /* PR_SET_NAME */, b); }

    struct cargado pg, ld;
    carga(prog, &pg);
    u64 entrada = pg.entry, base_ld = 0;
    if (pg.interp[0]) { carga(pg.interp, &ld); entrada = ld.entry; base_ld = ld.base; }

    /* pila nueva: argc, argv, envp, auxv y, arriba, las cadenas copiadas */
    u64 tampila = 8ul << 20;
    i64 m = S6(SYS_mmap, 0, tampila, 3, 0x22 | 0x20000 /* GROWSDOWN */, -1, 0);
    if (error_mmap(m)) muere("sin memoria para la pila");
    char *tope = (char *)m + tampila;
    i64 tot = nextra + nresto; u64 ne = 0; while (envp[ne]) ne++;
    char **ptrs = (char **)S6(SYS_mmap, 0, (tot + ne + 2) * sizeof(char *), 3, 0x22, -1, 0);
    if (error_mmap((i64)ptrs)) muere("sin memoria");
#define PON(s) ({ u64 _l = slen(s) + 1; tope -= _l; memcpy(tope, (s), _l); tope; })
    /* como el kernel: argumentos y entorno seguidos y en orden ascendente. wine-preloader (y quien reescribe su
     * título en argv) lo da por hecho; se ponen de atrás hacia delante porque la pila crece hacia abajo. */
    char *execfn = PON(exe);
    for (u64 i = ne; i--;) ptrs[tot + i] = PON(envp[i]);
    for (i64 i = nresto; i--;) ptrs[nextra + i] = PON(resto[i]);
    for (i64 i = nextra; i--;) ptrs[i] = PON(extra[i]);
    char *plat = PON("aarch64");
    tope -= 16; u8 *rnd = (u8 *)tope; S3(SYS_getrandom, rnd, 16, 0);
    u64 *s = (u64 *)((u64)tope & ~15ul);
    u64 nwords = 1 + (u64)tot + 1 + ne + 1 + 2 * 22;
    s -= nwords; s = (u64 *)((u64)s & ~15ul);
    u64 *w = s;
    *w++ = (u64)tot;
    for (i64 i = 0; i < tot; i++) *w++ = (u64)ptrs[i];
    *w++ = 0;
    for (u64 i = 0; i < ne; i++) *w++ = (u64)ptrs[tot + i];
    *w++ = 0;
    u64 hwcap = 0, hwcap2 = 0, vdso = 0, minsig = 0;
    for (u64 *a = aux; a[0] != AT_NULL; a += 2) {
        if (a[0] == AT_HWCAP) hwcap = a[1]; if (a[0] == AT_HWCAP2) hwcap2 = a[1];
        if (a[0] == AT_SYSINFO_EHDR) vdso = a[1]; if (a[0] == AT_MINSIGSTKSZ) minsig = a[1];
    }
#define AUX(t, v) do { *w++ = (t); *w++ = (u64)(v); } while (0)
    AUX(AT_PHDR, pg.phdr); AUX(AT_PHENT, sizeof(struct phdr)); AUX(AT_PHNUM, pg.phnum); AUX(AT_PAGESZ, PAGINA);
    AUX(AT_BASE, base_ld); AUX(AT_FLAGS, 0); AUX(AT_ENTRY, pg.entry); AUX(AT_UID, S0(SYS_getuid));
    AUX(AT_EUID, S0(SYS_getuid)); AUX(AT_GID, S0(SYS_getgid)); AUX(AT_EGID, S0(SYS_getgid)); AUX(AT_SECURE, 0);
    AUX(AT_RANDOM, rnd); AUX(AT_HWCAP, hwcap); AUX(AT_HWCAP2, hwcap2); AUX(AT_CLKTCK, 100); AUX(AT_PLATFORM, plat);
    AUX(AT_EXECFN, execfn);
    if (vdso) AUX(AT_SYSINFO_EHDR, vdso);
    if (minsig) AUX(AT_MINSIGSTKSZ, minsig);
    AUX(AT_NULL, 0);
    salta((u64)s, entrada);
}

__asm__(".text\n.global _start\n_start:\n mov x0, sp\n and sp, x0, #-16\n bl principal\n brk #0\n");
