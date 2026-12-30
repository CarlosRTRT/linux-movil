# GNOME en Wayland (experimental)

Interruptor «GNOME en Wayland» (Ubuntu GNOME con el modo rápido). Sin servidor X: `gnome-shell --wayland --headless`
dibuja un monitor virtual con la resolución del teléfono directo en los AHardwareBuffer que la app muestra en una
SurfaceView (`WaylandActivity`, `libvista.so`); toques, teclas y ratón van de la app directo a mutter (ver «Salida
directa»). Eso lo hace el mutter parchado (`build-support/wayland/compila-mutter.sh`; la sesión baja el de la versión
instalada del release `mutter-propio`). Sin él, `puente` (build-support/wayland/puente.c) recibe los cuadros por
PipeWire (captura de pantalla de mutter) y se los pasa a la app, con copia. Las apps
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
las pesadas Wayland gana en las dos cosas. Latencia del toque a la pantalla: más abajo.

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
DPI. `gpu-select.so` responde «sin systemd» en `sd_pid_get_user_unit` (con el cgroup de Android libsystemd daba otro
error y gnome-shell descartaba Xwayland).

OpenGL de las apps X11 con la Adreno: el Xwayland de Ubuntu no tiene glamor ni DRI3 porque toma su dispositivo del aviso
linux-dmabuf v4 de mutter, que sin dispositivo DRM no lo manda (solo ofrece la v3). Pero GBM y EGL sí funcionan sobre
`/dev/kgsl-3d0` con `MESA_LOADER_DRIVER_OVERRIDE=kgsl`. `build-support/wayland/xwayland-gbm-kgsl.patch` (compilado con
`compila-xwayland.sh`; la sesión baja el de la versión instalada del release `xwayland-propio` y lo copia a
`/usr/bin/Xwayland`, la ruta que usa mutter) hace dos cosas, solo si la sesión exporta `XWAYLAND_GBM_DEVICE`:
- toma el dispositivo de esa variable (`/dev/kgsl-3d0`) cuando no hay aviso v4;
- importa como implícitos (sin modificador) los búferes que llegan con un modificador que no está en la lista: el Mesa
  de lfdevs informa `0x4fa` para búferes lineales.
Con eso, `gpu-select.so` ya no deja de forzar kgsl en `XOpenDisplay`. Sin el Xwayland parchado (por ejemplo, tras una
actualización de xwayland sin archivo publicado), las apps X11 vuelven a llvmpipe: el GLX de kgsl sin DRI3 cortaba la
conexión.

| glmark2 en ventana 1280x720, S23 Ultra | Xwayland de Ubuntu (llvmpipe) | Xwayland propio (Adreno) |
|---|---|---|
| build | 287 FPS | 1603–1646 FPS |
| terrain | — | 281 FPS |

Las apps Wayland siguen igual (build ~1220). GIMP 2.10 (2D por glamor) y sus menús se ven bien.

## Latencia del toque a la pantalla

La app y `puente` la anotan solas en cada toque inicial (el primer cuadro que llega después se toma como su respuesta;
sirve con el escritorio quieto):
- `adb logcat -s vista` → `latencia: toque→cuadro A ms, →tomado B ms, →pantalla C ms`: desde la hora del MotionEvent
  hasta que llega el cuadro, SurfaceFlinger lo toma (latch) y sale en pantalla (valla de presentación).
- Sin entrada directa (mutter sin parchar), `/tmp/puente.log` → `latencia toque→cuadro de PipeWire D ms (fecha de mutter +E ms)`: desde que el toque llega a
  `puente` hasta que PipeWire le da el cuadro, y el momento de presentación que mutter le puso.

No incluye el escaneo del panel táctil (antes de la hora del MotionEvent). Medición: 30 toques con `input tap` al reloj
de la barra (abre y cierra el calendario), uno cada 0,8 s, S23 Ultra a 120 Hz (12 dic 2026). Para partir el tramo de
mutter se le pusieron marcas de tiempo temporales (no publicadas). Medianas:

| Tramo | ms |
|---|---|
| Android entrega el toque, `puente` lo inyecta por D-Bus; el cuadro vuelve de `puente` a la app | ~3 |
| mutter: espera al siguiente cuadro de su reloj (120 Hz) y GNOME Shell arma la escena | ~10 |
| GPU: dibujar el escritorio (el primer cuadro tras un rato quieto; en una animación seguida, ~7) | ~10 |
| GPU: copiarlo al búfer de la app (+ glFinish) | ~2,3 |
| PipeWire hasta `puente` | ~1 |
| Android: SurfaceFlinger lo toma en su siguiente vsync | ~5 |
| y sale en pantalla un refresco después | ~8 |
| **Total, toque → pantalla** | **~41** |

El salto por D-Bus (`NotifyTouchDown` de RemoteDesktop) cuesta ~0,44 ms ida y vuelta (`Peer.Ping` a mutter, 200
veces): pasar la entrada directo a mutter no cambiaría la latencia. Sacar PipeWire ahorraría ~1 ms. Lo grande es la GPU
dibujando el escritorio y las dos esperas a relojes que no están alineados (el de mutter y el vsync de Android).

### UBWC en gnome-shell

`start.sh` les quita a todos la compresión UBWC (`FD_MESA_DEBUG=noubwc`): termux-x11 lee los cuadros como memoria
lineal y, comprimidos, parpadean. En Wayland lo que dibuja mutter no sale de él (la GPU lo copia al búfer lineal de la
app), así que `gpu-select.so` se la devuelve a gnome-shell. Mismo método que arriba, alternando dos veces cada variante (12 dic 2026):

| | todo `noubwc` | gnome-shell con UBWC |
|---|---|---|
| GPU por cuadro, animación del calendario | 7,1–7,2 ms | 4,6 ms |
| Cuadros en la misma animación (30 toques) | 311–327 | 381–384 |
| Copia al búfer de la app | 2,3 ms | 1,8 ms |
| Toque → pantalla | 39,2–40,1 ms | 38,1–39,6 ms |
| Cuadros de GNOME por segundo con glmark2 terrain en ventana | 104 | 106 |

Las animaciones del escritorio salen más fluidas; la latencia casi no cambia (el primer cuadro tras el toque sigue
costando ~9 ms de GPU). Forzar `gmem` o `nogmem` daba lo mismo: lo que cuenta es quitar `noubwc`.

**La pista de UBWC tiene que ser la de Android.** Es el bit 18 de `TPL1_DBG_ECO_CNTL1` (0xb602), global en las Adreno
7xx. El driver de Android del S23 (V@0676.79) escribe `0x40700`, encendida; Mesa, en la 740, `0x724`, apagada
([mesa!29754](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/29754)). Si no coinciden, después de cada cuadro
que Android dibuja con la GPU las texturas comprimidas de GNOME se leen como ceros: fondo, dock y barra en negro mientras
un programa 3D dibuja en ventana. `gpu-select.so` lee el registro con KGSL al arrancar gnome-shell (vale 0 cuando la GPU
acaba de despertar, así que insiste hasta que Android dibuje: 2–18 intentos, menos de 60 ms) y exporta
`FD_DEV_FEATURES=enable_tp_ubwc_flag_hint=1` o `0`. Si en ~1 s no lo sabe, todo va sin comprimir.

Cuadros con el fondo negro, grabando la pantalla con glxgears en ventana y GNOME repintándola entera, una sesión nueva por
medida (28 dic 2026): sin igualar la pista, 0, 78, 78, 73 y 42 %; igualada, 0 % en siete de siete; sin comprimir, 0 % en
dos de dos. GPU por cuadro en la animación del calendario: 738 mil ciclos sin igualar, 724 mil igualada y 954 mil sin
comprimir. Leer los píxeles de vuelta (`glReadPixels`) no sirve para medirlo: esa lectura pasa por otra textura
comprimida y falla por su cuenta.

**Las apps también comprimen (Adreno 7xx).** Con la pista igualada, lo que GNOME abre (Xwayland, las apps del dock, la
terminal y lo que se lance en ella) hereda la compresión: sus búferes llegan a mutter con el modificador, nadie los lee
como lineales. Lo que activa D-Bus (Archivos) sigue con `noubwc`, igual que las otras generaciones de Adreno, sin probar.
S23, 29–30 dic 2026, alternando las variantes:

| | `noubwc` | con UBWC |
|---|---|---|
| glmark2 1080p sin ventana, OpenGL: terrain / shadow / refract | 155 / 270 / 89 FPS | 178 / 394 / 137 FPS |
| Lo mismo por Vulkan (Zink sobre Turnip) | 125 / 272 / 147 FPS | 162 / 454 / 187 FPS |
| glmark2 720p en ventana: terrain (Wayland) / refract (X11, una pasada) | 266 / 387 FPS | 298 / 573 FPS |
| Unigine Valley (Wine, DXVK, 720p) a 20 FPS fijos: millones de ciclos de GPU por segundo | 110 | 94 |

Cuadros con el fondo negro, glxgears comprimido en ventana: 0 % en tres sesiones de tres.

## Salida directa (mutter dibuja en los búferes de la app)

`mutter-salida-app.patch`: la imagen ya no pasa por ScreenCast, PipeWire ni `puente` (que no arranca), y desaparece la
copia de cada cuadro. mutter escucha en `/tmp/vista.sock`; cuando la app se conecta le pide 4 AHardwareBuffer, dibuja el
escritorio en uno libre, espera a la GPU y manda su inodo. La app lo muestra y responde `VISTA_LISTO` cuando lo suelta.

- clutter no deja cambiar el framebuffer de una vista (y solo se distribuye libmutter), así que se le cambia la textura
  de color a su FBO en cada cuadro. Cada búfer lleva su edad y mutter repinta lo que cambió desde que se usó.
- Los búferes son comprimidos (UBWC): en uno lineal se perdería más que lo que cuesta la copia. gralloc solo los da en
  RGBA, sin uso de CPU y con el bit de Qualcomm `AHARDWAREBUFFER_USAGE_VENDOR_0`; Mesa se negaba a importarlos en KGSL
  (`mesa-gl-servidor.patch`, desde gl-propio r3). Si la app o el Mesa instalado no pueden, usa lineales.
- Sin app conectada, o con los 4 búferes en manos de la app, pinta en una textura propia y repinta al soltarse uno.
- `/root/.sesion-env`: `export SALIDA=0` vuelve a PipeWire con `puente`; `export UBUNTU_MOVIL_LINEAL=1`, búferes lineales.
- Límite: un solo monitor virtual.

Medición: vista general abierta y cerrada 16 veces, S23 Ultra a 120 Hz, alternando los arranques (21 dic 2026):

| | PipeWire (2 arranques) | salida directa (3 arranques) |
|---|---|---|
| Cuadros que salen en el refresco siguiente | 75–76 % | 81–84 % |
| Cuadros mostrados | 641–646 | 679–685 |
| CPU de la sesión (100 % = un núcleo) | 47–50 % | 54–55 % |
| Toque → pantalla (un arranque, 19 toques) | 46,3 ms | 47,2 ms |

`es2gears` en ventana: 120 cuadros/s sin repetidos. La latencia no cambia: mandan la GPU y las esperas a los relojes.

## Reloj de Android (mutter al ritmo de la pantalla)

El monitor virtual de mutter no tiene vblank: daba cada cuadro por «presentado» al terminarlo, así que su reloj de
cuadros iba suelto respecto del de Android. Cada cuadro esperaba al azar a que SurfaceFlinger lo tomara y los dos
relojes de 120 Hz se desfasaban: refrescos que repetían el cuadro anterior aunque GNOME pudiera dar más.

- `libvista.so` publica en `<rootfs>/tmp/vista-reloj` cuándo tomó SurfaceFlinger su último cuadro (latch) y el periodo
  de la pantalla (`Display.refreshRate`, se actualiza si cambia). La rejilla solo se mueve si la fase se corre más de
  0,5 ms: el vaivén normal de SurfaceFlinger no la toca.
- `mutter-reloj-app.patch`: en el cambio de búfer del monitor virtual, mutter toma esa rejilla como si fuera el vblank
  de una pantalla. Apunta a terminar cada cuadro `UBUNTU_MOVIL_MARGEN_US` (2500) antes de una toma y, con las medidas de
  cuánto tarda en dibujar (el cambio de búfer es después del glFinish), arranca cada cuadro a tiempo. Con el reloj
  activo se salta el límite de cuadros de la captura: descartaba los que llegaban un periodo menos unos µs después del
  anterior. `UBUNTU_MOVIL_SIN_RELOJ=1` en `/root/.sesion-env` lo apaga. Sin el archivo (una app vieja) todo queda como
  antes.
- `puente` deja a la app tener tres cuadros (el de pantalla, el que SurfaceFlinger ya tomó y el nuevo): el de pantalla
  vuelve recién cuando sale el siguiente.
- El release `mutter-propio` lleva la revisión de los parches en la versión (`+2`, en `compila-mutter.sh` y
  `sesion-wayland.sh`), para que quien ya tiene el anterior baje el nuevo.

La app anota la fluidez cada 600 cuadros (`adb logcat -s vista` → `fluidez: 600 cuadros en X s, espera a
SurfaceFlinger A ms, refrescos repetidos R, descartados D`). Medición con `es2gears_wayland` en ventana (sigue el ritmo
del compositor), S23 Ultra a 120 Hz, alternando con y sin reloj (13 dic 2026):

| | sin reloj | reloj de Android |
|---|---|---|
| Cuadros por segundo (600 cuadros) | 103–104 | 102–120 |
| Refrescos que repiten cuadro, cada 600 cuadros | 89–100 (siempre) | 1–109, mediana ~32 (11 ventanas) |
| Toque → pantalla (30 toques al reloj de la barra) | 36,7–37,0 ms | 33,6–36,4 ms (34,6 con el publicado) |

Varía de una sesión a otra: en la mayoría casi no repite, en alguna queda cerca de sin reloj. Cuando un cuadro tarda más
de un refresco (el glFinish espera a la GPU, compartida con las apps) pierde su toma y se
repite uno; sacar la copia (fase 2) le da más margen. Un margen de 1–1,5 ms no bajó la latencia de forma clara.

## Entrada directa (sin escritorio remoto)

Antes la app le pasaba toques, teclas y ratón a `puente`, que los inyectaba por D-Bus con una sesión de escritorio
remoto de mutter (RemoteDesktop), y la captura iba enlazada a esa sesión. Ahora, con el mutter parchado:

- `mutter-entrada-app.patch` (en `meta-backend.c`): mutter escucha en `/tmp/vista-entrada.sock` los mismos mensajes
  `struct vista_evento` y los entra por dispositivos virtuales propios (teclado, puntero, pantalla táctil), con la misma
  conversión de coordenadas que la captura (píxeles del monitor → escena, según la escala) y de botones de evdev.
- `libvista.so` se conecta ahí y manda la entrada a mutter; si no está (mutter de Ubuntu, modo con copia), a `puente`
  como antes.
- `puente` con nuestro mutter (`UBUNTU_MOVIL_BUFERES`) pide solo la captura (ScreenCast), sin RemoteDesktop.
- Revisión de los parches `+3` en el release `mutter-propio`.

Probado (13 dic 2026): toques (abre y cierra el calendario), teclado en la terminal (la primera tecla ya no se pierde:
el truco del Shift suelto era de RemoteDesktop), rueda del ratón, movimiento y clic (se abre Archivos desde el dock).
Toque → pantalla igual que antes (~33–35 ms; el salto por D-Bus era ~0,2 ms). Sin el mutter publicado la sesión vuelve
a la copia con RemoteDesktop y la entrada sigue andando.
