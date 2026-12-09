# GNOME en Wayland (experimental)

Interruptor «GNOME en Wayland» (Ubuntu GNOME con el modo rápido). Sin servidor X: `gnome-shell --wayland --headless`
dibuja un monitor virtual con la resolución del teléfono; `puente` (build-support/wayland/puente.c) recibe sus cuadros
por PipeWire (sesión de escritorio remoto de mutter) y se los pasa a la app, que los muestra en una SurfaceView
(`WaylandActivity`, `libvista.so`) y le devuelve toques, teclas y ratón. Con el mutter parchado
(`build-support/wayland/compila-mutter.sh`; la sesión baja el de la versión instalada del release `mutter-propio`) mutter
pinta directo en AHardwareBuffers de la app: sin copias. Las apps
dibujan con la Adreno (Mesa del sistema, KGSL, `FD_KGSL_ENABLE_DMABUF=1` vía gpu-select.so). Lo lanza
`DesktopService`, así que Android no congela la sesión al salir de la app.

Archivos: `assets/sesion-wayland.sh` (la sesión), `assets/wayland-setup.sh` (instala PipeWire), `assets/puente`
(compilado en Ubuntu 24.04 arm64: `gcc -O2 -o puente puente.c $(pkg-config --cflags --libs libpipewire-0.3 gio-unix-2.0)`).

## Medición: misma sesión GNOME, Wayland contra X11 (termux-x11)

Galaxy S23 Ultra (Adreno 740), modo rápido, pantalla 3088x1440 en ambos, vista en primer plano. CPU = suma de todos los
procesos de la app (100 % = un núcleo). glmark2-es2 / glmark2-es2-wayland en ventana de 1280x720, 10 s por escena.
Una pasada de cada uno (7 dic 2026).

| | X11 | Wayland | |
|---|---|---|---|
| CPU en reposo | 10 % | 1 % | el servidor X solo ya gasta ~6 % |
| Memoria (PSS total) | 450 MB | 278 MB | −38 % (≈60 MB son los gsd-* que esta sesión no arranca) |
| glmark2 build | 2119 FPS · 130 % CPU | 1626 FPS · 64 % CPU | 1,6× más cuadros por CPU |
| glmark2 texture | 2230 FPS · 140 % | 1579 FPS · 65 % | 1,5× |
| glmark2 phong | 2273 FPS · 135 % | 1534 FPS · 64 % | 1,4× |
| glmark2 terrain | 307 FPS · 108 % | 337 FPS · 39 % | +10 % FPS, 3,0× por CPU |
| glmark2 refract | 363 FPS · 114 % | 398 FPS · 45 % | +10 % FPS, 2,8× por CPU |

En escenas livianas X11 da más FPS en bruto (muy por encima de los 120 Hz de la pantalla) a costa del doble de CPU; en
las pesadas Wayland gana en las dos cosas. No medido: latencia de toque a imagen (hace falta una cámara rápida).

Frecuencia: el monitor virtual se crea a la frecuencia máxima de la pantalla (`WxH@120` en el S23 Ultra); sin ella mutter
usa 60 Hz. Cuadros que SurfaceFlinger mostró de la capa de GNOME con glmark2 terrain: 48/s a 60 Hz, 70–98/s a 120 Hz
(varía con la temperatura del teléfono).

El glFinish que mutter hace en cada cuadro (`mutter-buferes-app.patch`; KGSL no tiene sincronización implícita) tarda
~4 ms con glmark2 terrain en ventana y ~5 ms a pantalla completa, de los 8,3 ms de un cuadro a 120 Hz. Pero no es lo que
frena: con un interruptor para saltarlo, mutter dio ~82 cuadros/s sin él y ~103 con él, en los dos órdenes (para
descartar la temperatura). El límite es la GPU compartida con la app; una fence en vez del glFinish no sumaría cuadros.

Teclado en pantalla: el botón ⌨ abre un teclado compacto (`Teclado.kt`) que flota encima sin mover la vista; se arrastra por ⠿.
Con la distribución `us+altgr-intl` (la sesión la pone si seguía la `us` de fábrica) escribe ñ, tildes, ¿ ¡ y €.

Apps solo de X11: mutter arranca Xwayland (la sesión ya no usa `--no-x11`) y la sesión pasa `DISPLAY` y `XAUTHORITY`
a las apps que lanza D-Bus. También arranca `gsd-xsettings` (en GNOME lo arranca systemd), que les da la escala y el
DPI. Dos arreglos en `gpu-select.so`: `sd_pid_get_user_unit` responde «sin systemd» (con el
cgroup de Android libsystemd daba otro error y gnome-shell descartaba Xwayland), y en `XOpenDisplay` se deja de forzar
kgsl: Xwayland no tiene glamor ni DRI3 (no hay dispositivo DRM) y el GLX de kgsl cortaba la conexión. Las apps X11 con
OpenGL usan llvmpipe (glmark2 build ~290 FPS); las Wayland siguen con la Adreno (~1220).

Pendiente: glamor sobre KGSL (OpenGL por GPU para las apps X11).
