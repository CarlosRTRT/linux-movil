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

#define SIN_EGL "/dev/null" // ningún proveedor EGL para libglvnd
#define EGL_PROPIO "/usr/share/ubuntu-movil/50_propio.json"

__attribute__((constructor)) static void gpu_select(void) {
    const char *nombre = program_invocation_short_name;
    const char *egl = getenv("__EGL_VENDOR_LIBRARY_FILENAMES");
    const char *escritorio = getenv("XDG_CURRENT_DESKTOP");
    // Solo en GNOME: sin compositor (XFCE) el cuadro de la app se copia a la pantalla, que no copia la GPU, y leer
    // un AHardwareBuffer con la CPU es más lento que la memoria de Mesa
    int propio = access(EGL_PROPIO, 4 /* R_OK */) == 0
            && (strcmp(nombre, "gnome-shell") == 0 || (escritorio && strstr(escritorio, "GNOME")));

    setenv("MESA_LOADER_DRIVER_OVERRIDE", "kgsl", 1);
    if (propio) {
        setenv("__GLX_VENDOR_LIBRARY_NAME", "propio", 1);
        setenv("MESA_DRI3_SERVER_PIXMAPS", "1", 1);
        setenv("FD_KGSL_ENABLE_DMABUF", "1", 1);
    } else if (strcmp(nombre, "gnome-shell") == 0) {
        setenv("FD_KGSL_ENABLE_DMABUF", "1", 1);
    } else {
        unsetenv("FD_KGSL_ENABLE_DMABUF"); // las apps quedan como antes
    }

    if (strcmp(nombre, "gnome-shell") == 0)
        setenv("glx_extension_override", "-GLX_OML_sync_control -GLX_SGI_video_sync -GLX_INTEL_swap_event", 1);
    else if (propio && strncmp(nombre, "firefox", 7) == 0)
        // ponytail: con búferes del servidor, el redibujado parcial de Firefox (WebRender) deja basura en la ventana,
        // aunque la edad del búfer sea 0. Sin la extensión dibuja cuadros enteros. Causa sin aislar; Nautilus y
        // VS Code se ven bien con ella.
        setenv("glx_extension_override", "-GLX_EXT_buffer_age", 1);
    else
        unsetenv("glx_extension_override");

    if (strncmp(nombre, "firefox", 7) == 0 || strcmp(nombre, "gfxtest") == 0) // gfxtest: su prueba de GPU
        setenv("__EGL_VENDOR_LIBRARY_FILENAMES", SIN_EGL, 1);
    else if (propio)
        setenv("__EGL_VENDOR_LIBRARY_FILENAMES", EGL_PROPIO, 1);
    else if (egl && strcmp(egl, SIN_EGL) == 0)
        unsetenv("__EGL_VENDOR_LIBRARY_FILENAMES"); // lo que Firefox abra sí tiene EGL
}
