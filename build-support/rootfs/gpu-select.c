/*
 * gpu-select.so: elige el driver de Mesa para cada proceso de la sesión gráfica (vía LD_PRELOAD).
 *
 * - Todos usan kgsl (GL nativo), también gnome-shell. Antes gnome-shell iba con Zink porque las texturas de
 *   ventana que entrega el servidor X (dmabuf) se leían vacías: kgsl solo importa dmabuf con
 *   FD_KGSL_ENABLE_DMABUF=1. Con eso, glmark2 en ventana pasa de 781 (Zink) a 1234. Con Zink, además, las apps
 *   GTK4 dejaban restos de cuadros viejos al redimensionar.
 * - gnome-shell no ve GLX_OML_sync_control, GLX_SGI_video_sync ni GLX_INTEL_swap_event: con ellas mutter consulta
 *   el contador de vblank (~330 veces/s) y presenta a un ritmo desparejo (~163 cuadros/s con pantalla de 120 Hz).
 *   Sin ellas usa su propio reloj y presenta 119-120 cuadros/s por flip. Con Zink, esas consultas además lo
 *   congelaban (kopperGetSyncValues, ver docs/presentacion-sin-copias.md, tanda 7).
 * - Firefox sin EGL: su prueba de GPU por EGL ve un dispositivo "por software" (Mesa no encuentra la Adreno en
 *   /dev/dri, está en /dev/kgsl) y Firefox dibuja todo con la CPU. Por GLX la reconoce acelerada y usa WebRender.
 *
 * - gnome-shell usa nuestro OpenGL (/opt/mesa-propio-gl, lo instala gl-setup.sh) con MESA_DRI3_SERVER_PIXMAPS=1:
 *   dibuja en búferes del servidor X (AHardwareBuffer) que Android muestra sin copiarlos. glmark2 en ventana pasa
 *   de 1559 a 1833 y el servidor X de 143 % a 99 % de CPU. glibc solo lee LD_LIBRARY_PATH al arrancar, así que
 *   gnome-shell se relanza una vez con ella; en el segundo arranque se restaura para que lo que abra use el Mesa del
 *   sistema. Si no está instalado, sigue con el del sistema.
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
int execvp(const char *file, char *const argv[]);
int snprintf(char *s, unsigned long n, const char *fmt, ...);

#define SIN_EGL "/dev/null" // ningún proveedor EGL para libglvnd
#define GL_PROPIO "/opt/mesa-propio-gl/lib/aarch64-linux-gnu"

static void gl_propio(char **argv) {
    const char *antes = getenv("UM_LD_LIBRARY_PATH"); // marca del relanzamiento: el valor original
    if (antes) {
        if (*antes) setenv("LD_LIBRARY_PATH", antes, 1); else unsetenv("LD_LIBRARY_PATH");
        unsetenv("UM_LD_LIBRARY_PATH");
        setenv("MESA_DRI3_SERVER_PIXMAPS", "1", 1);
        return;
    }
    if (access(GL_PROPIO "/libgallium-27.0.0-devel.so", 4 /* R_OK */) != 0)
        return;
    antes = getenv("LD_LIBRARY_PATH");
    char ruta[4096];
    snprintf(ruta, sizeof ruta, "%s%s%s", GL_PROPIO, antes && *antes ? ":" : "", antes ? antes : "");
    setenv("UM_LD_LIBRARY_PATH", antes ? antes : "", 1);
    setenv("LD_LIBRARY_PATH", ruta, 1);
    execvp(argv[0], argv);
    unsetenv("UM_LD_LIBRARY_PATH"); // no se pudo relanzar: sigue con el Mesa del sistema
}

// glibc pasa argc/argv/envp a los constructores
__attribute__((constructor)) static void gpu_select(int argc, char **argv) {
    (void)argc;
    const char *nombre = program_invocation_short_name;
    setenv("MESA_LOADER_DRIVER_OVERRIDE", "kgsl", 1);
    if (strcmp(nombre, "gnome-shell") == 0) {
        gl_propio(argv);
        setenv("FD_KGSL_ENABLE_DMABUF", "1", 1);
        setenv("glx_extension_override", "-GLX_OML_sync_control -GLX_SGI_video_sync -GLX_INTEL_swap_event", 1);
        return;
    }
    unsetenv("FD_KGSL_ENABLE_DMABUF"); // las apps quedan como antes
    unsetenv("MESA_DRI3_SERVER_PIXMAPS");
    unsetenv("glx_extension_override");
    const char *egl = getenv("__EGL_VENDOR_LIBRARY_FILENAMES");
    if (strncmp(nombre, "firefox", 7) == 0 || strcmp(nombre, "gfxtest") == 0) // gfxtest: su prueba de GPU
        setenv("__EGL_VENDOR_LIBRARY_FILENAMES", SIN_EGL, 1);
    else if (egl && strcmp(egl, SIN_EGL) == 0)
        unsetenv("__EGL_VENDOR_LIBRARY_FILENAMES"); // lo que Firefox abra sí tiene EGL
}
