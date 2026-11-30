/*
 * gpu-select.so: elige el driver de Mesa para cada proceso de la sesión gráfica (vía LD_PRELOAD).
 *
 * - gnome-shell compone con Zink (OpenGL sobre el Vulkan de la Adreno): con el driver GL kgsl las
 *   texturas de ventana que entrega el servidor X se leen vacías.
 * - Todo lo demás usa kgsl (GL nativo): con Zink, las apps GTK4 dejaban restos de cuadros viejos
 *   al redimensionar.
 *
 * Sin el preload, los programas que lanza GNOME heredarían el driver de gnome-shell.
 *
 * Es para glibc (Ubuntu), no para Android. Se compila con el clang del NDK, sin cabeceras:
 *   clang --target=aarch64-linux-gnu -O2 -fPIC -shared -nostdlib -fno-stack-protector \
 *         -fuse-ld=lld -Wl,-soname,gpu-select.so -o app/src/main/assets/gpu-select.so gpu-select.c
 */
extern char *program_invocation_short_name;
int setenv(const char *name, const char *value, int overwrite);
int strcmp(const char *a, const char *b);

__attribute__((constructor)) static void gpu_select(void) {
    setenv("MESA_LOADER_DRIVER_OVERRIDE",
           strcmp(program_invocation_short_name, "gnome-shell") == 0 ? "zink" : "kgsl", 1);
}
