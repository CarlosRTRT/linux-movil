/*
 * gpu-select.so: elige el driver de Mesa para cada proceso de la sesión gráfica (vía LD_PRELOAD).
 *
 * - Todos usan kgsl (GL nativo), también gnome-shell. Antes gnome-shell iba con Zink porque las texturas de
 *   ventana que entrega el servidor X (dmabuf) se leían vacías: kgsl solo importa dmabuf con
 *   FD_KGSL_ENABLE_DMABUF=1. Con eso, glmark2 en ventana pasa de 781 (Zink) a 1234. Con Zink, además, las apps
 *   GTK4 dejaban restos de cuadros viejos al redimensionar.
 * - En GNOME, todos usan nuestro OpenGL si está instalado (gl-setup.sh): un "vendor" aparte de glvnd (propio), elegido con
 *   __GLX_VENDOR_LIBRARY_NAME y __EGL_VENDOR_LIBRARY_FILENAMES, con MESA_DRI3_SERVER_PIXMAPS=1. Dibuja en búferes que
 *   reserva el servidor X (AHardwareBuffer): Android muestra el cuadro de GNOME sin copiarlo, y el servidor copia los
 *   de las apps a sus ventanas con la GPU. Necesita FD_KGSL_ENABLE_DMABUF=1 para importar esos búferes.
 * - gnome-shell no ve GLX_OML_sync_control, GLX_SGI_video_sync ni GLX_INTEL_swap_event: con ellas mutter consulta
 *   el contador de vblank (~330 veces/s) y presenta a un ritmo desparejo (~163 cuadros/s con pantalla de 120 Hz).
 *   Sin ellas usa su propio reloj y presenta 119-120 cuadros/s por flip. Con Zink, esas consultas además lo
 *   congelaban (kopperGetSyncValues, ver docs/presentacion-sin-copias.md, tanda 7).
 * - Firefox sin EGL: su prueba de GPU por EGL ve un dispositivo "por software" (Mesa no encuentra la Adreno en
 *   /dev/dri, está en /dev/kgsl) y Firefox dibuja todo con la CPU. Por GLX la reconoce acelerada y usa WebRender.
 *
 * - gnome-shell solo acepta Xwayland si systemd responde que no administra la sesión (ENODATA). Con el cgroup de
 *   Android (0::/apps/uid_N/pid_N) libsystemd devuelve otro error y GNOME descarta Xwayland: aquí nada lo administra.
 *
 * Sin el preload, los programas que lanza GNOME heredarían el driver de gnome-shell.
 *
 * Es para glibc (Ubuntu), no para Android. Se compila con el clang del NDK, sin cabeceras:
 *   clang --target=aarch64-linux-gnu -O2 -fPIC -shared -nostdlib -fno-stack-protector \
 *         -fuse-ld=lld -Wl,-soname,gpu-select.so -o app/src/main/assets/gpu-select.so gpu-select.c
 */
extern char *program_invocation_short_name;
int setenv(const char *name, const char *value, int overwrite);
int unsetenv(const char *name);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, unsigned long n);
char *getenv(const char *name);
int access(const char *path, int mode);
char *strstr(const char *haystack, const char *needle);
void *dlsym(void *handle, const char *symbol);
#define RTLD_NEXT ((void *)-1l)
void *dlopen(const char *path, int flags);
int open(const char *path, int flags, ...);
int close(int fd);
int ioctl(int fd, unsigned long request, ...);
void *mmap(void *addr, unsigned long len, int prot, int flags, int fd, long off);
int munmap(void *addr, unsigned long len);
int usleep(unsigned us);
int dprintf(int fd, const char *format, ...);

#define SIN_EGL "/dev/null" // ningún proveedor EGL para libglvnd
#define EGL_PROPIO "/usr/share/ubuntu-movil/50_propio.json"

/* La «pista» de UBWC (bit 18 de TPL1_DBG_ECO_CNTL1) es un ajuste global de las Adreno 7xx y tiene que ser igual en todos
 * los drivers. Si Android la usa y el nuestro no, después de cada cuadro suyo la GPU lee negras las texturas comprimidas:
 * el fondo de GNOME se iba a negro con un programa 3D en ventana. Mesa no conoce la de Android y supone una por modelo
 * (en la 740, apagada; la S23 con One UI la tiene encendida). Aquí se le pregunta a la GPU: el registro guarda lo que
 * puso el último que la usó, o 0 si acaba de despertar, y al arrancar la sesión solo dibuja Android (la barra de
 * progreso de la app). Se le pasa a Mesa por FD_DEV_FEATURES, que heredan las apps.
 * Si en ~1 s no se supo (p. ej. pantalla apagada), todo va sin comprimir, que nunca falla. */
#define TPL1_DBG_ECO_CNTL1 0xb602
#define ADRENO_7XX 2
static int iguala_pista_ubwc(void) { // 0: no se supo; 1: esta GPU no tiene la pista; ADRENO_7XX: igualada
    struct { unsigned dispositivo, chip, mmu; unsigned long gmem; unsigned gpu; unsigned long tam_gmem; } info = { 0 };
    struct { unsigned tipo; void *valor; unsigned long tam; } prop = { 1 /* DEVICE_INFO */, &info, sizeof info };
    struct { unsigned banderas, id; } ctx = { 0x12 /* NO_GMEM_ALLOC | PREAMBLE */, 0 };
    struct { unsigned id, banderas; unsigned long tam, mapa, gpu, x[2]; } mem = { .tam = 4096 };
    unsigned valor = 0;
    int fd = open("/dev/kgsl-3d0", 02000002 /* O_RDWR | O_CLOEXEC */);

    if (fd < 0) return 0;
    ioctl(fd, 0xC0180902 /* DEVICE_GETPROPERTY */, &prop);
    if (info.chip >> 24 != 0x43 && (info.chip >> 16 < 0x0701 || info.chip >> 24 > 7)) { // 0701… y 43…: Adreno 7xx
        close(fd);
        return 1; // otra generación: no tiene la pista, comprime como siempre
    }
    volatile unsigned *p = (void *)-1l;
    if (ioctl(fd, 0xC0080913 /* DRAWCTXT_CREATE */, &ctx) == 0 && ioctl(fd, 0xC0300934 /* GPUMEM_ALLOC_ID */, &mem) == 0)
        p = mmap(0, 4096, 3 /* leer y escribir */, 1 /* MAP_SHARED */, fd, (long)mem.id << 12);
    if (p != (void *)-1l) {
        p[0] = 0x703e8003; // CP_REG_TO_MEM: un registro a la palabra 16 de este mismo búfer
        p[1] = TPL1_DBG_ECO_CNTL1 | 1 << 18;
        p[2] = (unsigned)(mem.gpu + 64); p[3] = (mem.gpu + 64) >> 32;
        for (int i = 0; i < 300 && !valor; i++) {
            struct { unsigned long desde, gpu, tam; unsigned banderas, id; } ib = { 0, mem.gpu, 16, 1 /* IB */, mem.id };
            struct { unsigned long banderas, ibs; unsigned tam_ib, num_ib; unsigned long objs; unsigned tam_obj, num_obj;
                     unsigned long sinc; unsigned tam_sinc, num_sinc, ctx, marca; }
                orden = { .banderas = 4 /* SUBMIT_IB_LIST */, .ibs = (unsigned long)&ib, .tam_ib = sizeof ib, .num_ib = 1, .ctx = ctx.id };
            if (ioctl(fd, 0xC040094A /* GPU_COMMAND */, &orden) != 0) break;
            struct { unsigned ctx, marca, ms; } espera = { ctx.id, orden.marca, 1000 };
            if (ioctl(fd, 0x400C0907 /* DEVICE_WAITTIMESTAMP_CTXTID */, &espera) != 0) break;
            valor = p[16];
            if (!valor) usleep(1000);
        }
        munmap((void *)p, 4096);
    }
    close(fd); // suelta también el contexto y la memoria
    if (valor)
        setenv("FD_DEV_FEATURES", valor & 1 << 18 ? "enable_tp_ubwc_flag_hint=1" : "enable_tp_ubwc_flag_hint=0", 1);
    dprintf(2, "Ubuntu Móvil: pista de UBWC de Android: %s (%x)\n",
            !valor ? "no se supo, GNOME sin comprimir" : valor & 1 << 18 ? "sí" : "no", valor);
    return valor ? ADRENO_7XX : 0;
}

__attribute__((constructor)) static void gpu_select(void) {
    const char *nombre = program_invocation_short_name;
    const char *egl = getenv("__EGL_VENDOR_LIBRARY_FILENAMES");
    const char *escritorio = getenv("XDG_CURRENT_DESKTOP");
    // Solo en GNOME: sin compositor (XFCE) el cuadro de la app se copia a la pantalla, que no copia la GPU, y leer
    // un AHardwareBuffer con la CPU es más lento que la memoria de Mesa
    // Sesión Wayland (build-support/wayland): las apps usan el Mesa del sistema (lfdevs), que en Wayland abre la Adreno
    // directo y reparte sus búferes como dma-buf (FD_KGSL_ENABLE_DMABUF=1; sin él mutter no puede mostrarlos). El
    // nuestro solo tiene la plataforma X11; gnome-shell lo sigue usando (pinta sin pantalla).
    const char *sesion = getenv("XDG_SESSION_TYPE");
    int wayland = sesion && strcmp(sesion, "wayland") == 0;
    int propio = access(EGL_PROPIO, 4 /* R_OK */) == 0
            && (strcmp(nombre, "gnome-shell") == 0 || (!wayland && escritorio && strstr(escritorio, "GNOME")));

    setenv("MESA_LOADER_DRIVER_OVERRIDE", "kgsl", 1);
    if (propio) {
        setenv("__GLX_VENDOR_LIBRARY_NAME", "propio", 1);
        setenv("MESA_DRI3_SERVER_PIXMAPS", "1", 1);
        setenv("FD_KGSL_ENABLE_DMABUF", "1", 1);
    } else if (strcmp(nombre, "gnome-shell") == 0 || wayland) {
        setenv("FD_KGSL_ENABLE_DMABUF", "1", 1);
        unsetenv("__GLX_VENDOR_LIBRARY_NAME"); unsetenv("MESA_DRI3_SERVER_PIXMAPS"); // heredadas de gnome-shell
    } else {
        unsetenv("FD_KGSL_ENABLE_DMABUF"); // las apps quedan como antes
    }

    // Sesión Wayland: gnome-shell con la compresión UBWC que start.sh les quita a todos (el servidor X leía los cuadros
    // como lineales y parpadeaban). Lo que dibuja mutter no sale de él: la GPU lo copia al búfer lineal de la app. Le
    // baja la GPU de 7,2 a 4,4 ms por cuadro animado (docs/wayland.md). En las Adreno 7xx la heredan sus hijos (Xwayland y
    // las apps), con la misma pista: entregan sus búferes a mutter con el modificador. En las demás, sin probar, siguen
    // con noubwc.
    const char *fd = getenv("FD_MESA_DEBUG");
    int pista = 0;
    if (wayland && strcmp(nombre, "gnome-shell") == 0 && fd && strcmp(fd, "noubwc") == 0 && (pista = iguala_pista_ubwc())) {
        unsetenv("FD_MESA_DEBUG");
        if (pista == ADRENO_7XX) unsetenv("TU_DEBUG");
        else setenv("UBUNTU_MOVIL_FD_MESA_DEBUG", "noubwc", 1);
    } else if (!fd && (fd = getenv("UBUNTU_MOVIL_FD_MESA_DEBUG")))
        setenv("FD_MESA_DEBUG", fd, 1);

    if (strcmp(nombre, "gnome-shell") == 0)
        setenv("glx_extension_override", "-GLX_OML_sync_control -GLX_SGI_video_sync -GLX_INTEL_swap_event", 1);
    else if (propio && strncmp(nombre, "firefox", 7) == 0)
        // ponytail: con búferes del servidor, el redibujado parcial de Firefox (WebRender) deja basura en la ventana,
        // aunque la edad del búfer sea 0. Sin la extensión dibuja cuadros enteros. Causa sin aislar; Nautilus y
        // VS Code se ven bien con ella.
        setenv("glx_extension_override", "-GLX_EXT_buffer_age", 1);
    else
        unsetenv("glx_extension_override");

    if (!wayland && (strncmp(nombre, "firefox", 7) == 0 || strcmp(nombre, "gfxtest") == 0)) // gfxtest: su prueba de GPU
        setenv("__EGL_VENDOR_LIBRARY_FILENAMES", SIN_EGL, 1); // en Wayland Firefox solo tiene EGL
    else if (propio)
        setenv("__EGL_VENDOR_LIBRARY_FILENAMES", EGL_PROPIO, 1);
    else if (egl && (strcmp(egl, SIN_EGL) == 0 || strcmp(egl, EGL_PROPIO) == 0))
        unsetenv("__EGL_VENDOR_LIBRARY_FILENAMES"); // lo que abra Firefox sí tiene EGL; en Wayland, el de gnome-shell no
}

/* Ver arriba (Xwayland en GNOME): la sesión no la administra systemd. -61 = -ENODATA */
int sd_pid_get_user_unit(int pid, char **unit) { (void)pid; (void)unit; return -61; }

/* Apps X11 en la sesión Wayland con el Xwayland de Ubuntu: no tiene glamor ni DRI3 (le falta un dispositivo DRM: la
 * Adreno está en /dev/kgsl) y el GLX de kgsl cierra la conexión (XIO error 25) en vez de caer a software. Sin forzar
 * kgsl, Mesa usa llvmpipe y la app abre (glmark2 build: ~290 FPS). Toda app GLX abre la pantalla con XOpenDisplay antes
 * de iniciar GL; las Wayland no la llaman y siguen con la Adreno. gnome-shell también se conecta (es el gestor de
 * ventanas de Xwayland), pero ya cargó su driver. Con el Xwayland parchado (la sesión exporta XWAYLAND_GBM_DEVICE)
 * hay glamor sobre KGSL y las apps X11 siguen con la Adreno. */
void *XOpenDisplay(const char *nombre) {
    static void *(*real)(const char *);
    const char *sesion = getenv("XDG_SESSION_TYPE");
    if (sesion && strcmp(sesion, "wayland") == 0 && !getenv("XWAYLAND_GBM_DEVICE")
            && strcmp(program_invocation_short_name, "gnome-shell") != 0)
        unsetenv("MESA_LOADER_DRIVER_OVERRIDE");
    if (!real) real = (void *(*)(const char *))dlsym(RTLD_NEXT, "XOpenDisplay");
    // RTLD_NEXT no ve la libX11 que llegó con un dlopen (Steam: steamui.so) y se llamaba a 0. Prueba, dentro de la sesión:
    // python3 -c 'import ctypes as c; c.CDLL("libXtst.so.6"); f=c.CDLL(None).XOpenDisplay; f.restype=c.c_void_p; print(f(None))'
    void *x11 = real ? 0 : dlopen("libX11.so.6", 1 /* RTLD_LAZY */);
    if (x11) real = (void *(*)(const char *))dlsym(x11, "XOpenDisplay");
    return real ? real(nombre) : 0;
}
