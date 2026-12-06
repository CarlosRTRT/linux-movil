/*
 * gpu-select.so: elige el driver de Mesa para cada proceso de la sesión gráfica (vía LD_PRELOAD).
 *
 * - gnome-shell compone con Zink (OpenGL sobre el Vulkan de la Adreno): con el driver GL kgsl las
 *   texturas de ventana que entrega el servidor X se leen vacías.
 * - Todo lo demás usa kgsl (GL nativo): con Zink, las apps GTK4 dejaban restos de cuadros viejos
 *   al redimensionar.
 * - gnome-shell no ve GLX_OML_sync_control ni GLX_SGI_video_sync: con ellas mutter pide en cada cuadro el contador de
 *   vblank, y Zink (kopperGetSyncValues) espera sin límite una respuesta que descarta si otro hilo usó la conexión
 *   (compara full_sequence en vez de un serial). GNOME se congelaba para siempre con un video (el audio seguía).
 *   Sin ellas mutter usa su propio reloj. Ver docs/presentacion-sin-copias.md (tanda 7).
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
    if (strcmp(nombre, "gnome-shell") == 0) {
        setenv("MESA_LOADER_DRIVER_OVERRIDE", "zink", 1);
        setenv("glx_extension_override", "-GLX_OML_sync_control -GLX_SGI_video_sync", 1);
        return;
    }
    setenv("MESA_LOADER_DRIVER_OVERRIDE", "kgsl", 1);
    unsetenv("glx_extension_override"); // las apps (kgsl, cargador DRI3) no tienen el fallo
    const char *egl = getenv("__EGL_VENDOR_LIBRARY_FILENAMES");
    if (strncmp(nombre, "firefox", 7) == 0 || strcmp(nombre, "gfxtest") == 0) // gfxtest: su prueba de GPU
        setenv("__EGL_VENDOR_LIBRARY_FILENAMES", SIN_EGL, 1);
    else if (egl && strcmp(egl, SIN_EGL) == 0)
        unsetenv("__EGL_VENDOR_LIBRARY_FILENAMES"); // lo que Firefox abra sí tiene EGL
}
