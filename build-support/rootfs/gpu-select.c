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

#define SIN_EGL "/dev/null" // ningún proveedor EGL para libglvnd

__attribute__((constructor)) static void gpu_select(void) {
    const char *nombre = program_invocation_short_name;
    setenv("MESA_LOADER_DRIVER_OVERRIDE", "kgsl", 1);
    if (strcmp(nombre, "gnome-shell") == 0) {
        setenv("FD_KGSL_ENABLE_DMABUF", "1", 1);
        setenv("glx_extension_override", "-GLX_OML_sync_control -GLX_SGI_video_sync -GLX_INTEL_swap_event", 1);
        return;
    }
    unsetenv("FD_KGSL_ENABLE_DMABUF"); // las apps quedan como antes
    unsetenv("glx_extension_override");
    const char *egl = getenv("__EGL_VENDOR_LIBRARY_FILENAMES");
    if (strncmp(nombre, "firefox", 7) == 0 || strcmp(nombre, "gfxtest") == 0) // gfxtest: su prueba de GPU
        setenv("__EGL_VENDOR_LIBRARY_FILENAMES", SIN_EGL, 1);
    else if (egl && strcmp(egl, SIN_EGL) == 0)
        unsetenv("__EGL_VENDOR_LIBRARY_FILENAMES"); // lo que Firefox abra sí tiene EGL
}
