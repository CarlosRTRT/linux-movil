# Cuadros a la pantalla sin pasar por la CPU

Experimento en curso. Objetivo: que lo que dibuja la GPU desde Ubuntu llegue a la pantalla de Android sin que la CPU
copie cada cuadro.

## Cómo llega hoy un cuadro

```
App (Mesa: freedreno o Turnip/Zink) ──dma-buf lineal (DRI3)──► servidor X (termux-x11)
   ① el servidor lo copia con la CPU (pixman: EXA sin aceleración) a la pantalla raíz, un AHardwareBuffer
   ② la Activity muestrea la pantalla raíz con la GPU (EGLImage de AHardwareBuffer): sin copia
```

Con el *flip* de Present (activado desde la PR #21 con `TERMUX_X11_FORCE_FLIP=1`), un búfer a pantalla completa se
salta ①, pero al ser un fd importado la Activity lo sube con `glTexSubImage2D` (`renderer.cpp`): sigue siendo una
copia por CPU, solo que en otro sitio.

## Mediciones (S23 Ultra, glmark2 `build`, 3088×1440)

| | FPS | CPU del servidor X |
|---|---|---|
| GPU sola (`--off-screen -s 3088x1440`) | 449 | — |
| GNOME, presentando, sin flip | 212–226 | 100–128 % |
| GNOME, con flip | 268 | ~114 % |
| XFCE, sin flip / con flip | 336 / 347 | |

Presentar costaba la mitad del rendimiento y más de un núcleo de CPU. GNOME (Zink) entrega una cadena de 3 búferes de
3088×1440 con modificador 0 (lineal); se ve activando `/root/.x11-debug` (`DRI3: imported raw fd, modifier 0`).

## Lo que no se puede: importar el dma-buf en el lado de Android

Para mostrar el búfer de la app sin copias, la Activity tendría que convertirlo en textura. El driver de Android de la
Adreno 740 no lo permite:
- EGL (`dumpsys SurfaceFlinger`): no tiene `EGL_EXT_image_dma_buf_import`; solo `EGL_ANDROID_image_native_buffer`.
- Vulkan (`cmd gpu vkjson`): no tiene `VK_EXT_external_memory_dma_buf`; solo `VK_ANDROID_external_memory_android_hardware_buffer` y fd opacos.

## Lo que sí: que la memoria la reserve Android

Invertir quién reserva: un `AHardwareBuffer` (que Android muestra sin copias) y que la GPU, desde Ubuntu, dibuje en
su memoria. **Prueba de concepto superada** (`build-support/presentacion/`):

1. `ahb_srv` (NDK) reserva un `AHardwareBuffer` RGBA de 640×360 (uso GPU + CPU_READ_OFTEN) y saca su dma-buf con la
   vía pública: `AHardwareBuffer_sendHandleToUnixSocket` a un `socketpair` propio; el primer fd es el dma-buf
   (`/dmabuf:`, 921 600 bytes, stride 640 px).
2. Se lo pasa por el socket abstracto `@ahb-poc` a `vk_cliente` (Ubuntu, a través del traductor).
3. `vk_cliente` lo importa con Turnip como `VkImage` lineal (`VK_EXT_external_memory_dma_buf` +
   `VK_EXT_image_drm_format_modifier`, modificador 0, `rowPitch` = stride), lo borra a azul y copia un degradado.
4. `ahb_srv` lo lee con `AHardwareBuffer_lock`: **0 de 230 400 píxeles distintos**. Misma memoria, disposición lineal.

Cómo repetirla: compilar `ahb_srv.c` con el NDK y `vk_cliente.c` en Ubuntu (`gcc -O2 -o vk_cliente vk_cliente.c
-lvulkan`, necesita `libvulkan-dev`), y lanzar ambos con `run-as` (mismo dominio de SELinux, para el socket):
primero `ahb_srv`, luego `vk_cliente` con el traductor y `gpu`.

## Nuestro propio Turnip (tanda 1, hecho)

Para cambiar cómo presenta Mesa hay que compilarlo. Basta con Turnip (el driver Vulkan): ahí vive el WSI de X11 y Zink
(OpenGL sobre Vulkan, el de GNOME) lo usa por debajo; el resto del Mesa de lfdevs se queda igual.

- Código: el mismo commit que la versión de lfdevs que instala la app (`b84f02a`, `mesa-27.0.0-devel-20261025-r2`).
- Se compila **en el propio teléfono**, dentro de Ubuntu: `build-support/presentacion/compila-turnip.sh`, unos
  3 minutos con 8 núcleos. Se instala aparte en `/opt/mesa-propio` y se elige por programa con
  `VK_DRIVER_FILES=/opt/mesa-propio/share/vulkan/icd.d/freedreno_icd.aarch64.json`.
- Preparación (una vez): con la orden `sh` de la app (necesita root, PRoot) `apt-get install ninja-build python3-venv
  python3-mako python3-yaml python3-packaging libdrm-dev glslang-tools bison flex libx11-xcb-dev libxcb-dri3-dev
  libxcb-present-dev libxcb-sync-dev libxcb-xfixes0-dev libxcb-randr0-dev libxcb-shm0-dev libxshmfence-dev
  libxrandr-dev libexpat1-dev libzstd-dev zlib1g-dev pkg-config git`; Meson ≥ 1.4 (Ubuntu trae 1.3) en un venv:
  `python3 -m venv --system-site-packages /opt/meson && /opt/meson/bin/pip install 'meson>=1.5,<1.8'`; y el código en
  `/root/mesa` (`git fetch --depth 1 https://github.com/lfdevs/mesa-for-android-container.git <commit>`).
- Trampa: con solo Turnip y `freedreno-kmds=kgsl`, Meson decide que no hay DRM, la plataforma DRI queda en `none` y el
  WSI de X11 pierde DRI3: Zink a pantalla completa daba **22 FPS**. Se evita con `freedreno-kmds=kgsl,msm` (en el
  teléfono no hay `/dev/dri` y Turnip usa KGSL). Señal rápida: `strings libvulkan_freedreno.so | grep -c xshmfence`
  da 13 en un binario bueno y 0 en el malo.
- Resultado, glmark2 `build` por Zink (el segundo en correr baja por calor):

  | | propio (1º) | lfdevs (2º) |
  |---|---|---|
  | sin pantalla, 3088×1440 | 429 FPS | 347 FPS |
  | pantalla completa | 294 FPS | 259 FPS |

## Cuadros sin copias (tanda 2, funciona; experimental)

El servidor reserva la memoria de cada imagen de la cadena como `AHardwareBuffer` y Mesa dibuja directamente en ella.
Al presentar a pantalla completa, el *flip* entrega ese `AHardwareBuffer` a la Activity, que lo muestra como textura
(EGLImage) sin subir nada: ni la CPU del servidor ni `glTexSubImage2D` tocan el cuadro.

- **Servidor** (`third_party/patches/termux-x11/0002-pixmaps-ahardwarebuffer.patch`): con
  `TERMUX_X11_AHB_PIXMAPS=1`, `fds_from_pixmap` convierte el pixmap en `AHardwareBuffer` y entrega su dma-buf (la
  misma técnica que la prueba de concepto: `AHardwareBuffer_sendHandleToUnixSocket` a un `socketpair`, primer fd).
- **Mesa** (`build-support/presentacion/mesa-ubuntu-movil.patch`, lo aplica `compila-turnip.sh`): con
  `MESA_VK_WSI_SERVER_PIXMAPS=1`, el WSI de X11 no reserva sus imágenes: pide un pixmap al servidor
  (`CreatePixmap` + `DRI3BuffersFromPixmap`), lo importa como `VkImage` lineal con el *stride* del servidor y lo
  presenta tal cual (sin `PixmapFromBuffers`). Solo lineal; si algo falla lo dice por stderr.
- Trampa: `image_info.image_type` no sirve para saber si la cadena es DRM, porque `wsi_configure_image()` pone la
  estructura a cero después de fijarlo (siempre vale 0, CPU).
- Para probarlo: `TERMUX_X11_AHB_PIXMAPS=1` en `/root/.x11-env` (reiniciar la sesión) y la app con
  `VK_DRIVER_FILES=…/mesa-propio/…json MESA_VK_WSI_SERVER_PIXMAPS=1`. Con `/root/.x11-debug`, el registro del
  servidor muestra `DRI3: exported pixmap 3088x1440 stride 12544 type 3` (3 = AHardwareBuffer).

Resultado (S23, XFCE, glmark2 `build` por Zink a pantalla completa, 3088×1440, misma sesión y driver):

| | FPS | hilo principal del servidor X | hilo que dibuja la pantalla |
|---|---|---|---|
| copia (lo de hoy) | 275–277 | 100 % | ~4 % |
| **sin copias** | **401** | 100 % | ~10 % |

**+45 %**, cerca del límite de la GPU sola (~430–450 sin presentar), y la imagen sale correcta. El hilo principal del
servidor X (`Thread-2`) va al 100 % en los dos modos: ahora es lo que limita. Para ver en qué gasta hace falta
`simpleperf`, que pide `setprop security.perf_harden 0`.

Pendiente antes de activarlo por defecto:
- GNOME: comprobar qué usa mutter para presentar (si va por Zink/Vulkan se beneficia; si va por OpenGL freedreno,
  habría que hacer lo mismo en `loader_dri3_helper`).
- Ventanas que no ocupan toda la pantalla: el servidor las copia con la CPU leyendo el `AHardwareBuffer` (bloqueado
  de forma permanente para la CPU); vigilar que no salgan datos viejos de la caché.
- Sincronización: el servidor muestra el cuadro sin esperar explícitamente a la GPU; en las pruebas no se vio nada
  raro, pero no está garantizado.
- ~~Llevar el Turnip propio a la app~~: hecho en la tanda 4 (ver abajo).

## Tanda 3: el flip de verdad (perfilando el servidor)

Con `simpleperf` (`adb shell setprop security.perf_harden 0`, y `simpleperf record --app com.coddily.ubuntu -t <hilo>`
desde `adb shell`, no desde `run-as`) el hilo principal del servidor (`Thread-2`) resultó estar copiando cada cuadro
con la CPU (`present_execute_copy` → `pixman_composite_src_8888_8888`, 80–95 %): **el flip no ocurría**. Tres causas:

1. **picom** (instalado a mano en este teléfono para probar compositores; arranca por `/etc/xdg/autostart`): redirige
   todas las ventanas, también las de pantalla completa, y vuelve a componer con XRender. Sin `unredir-if-possible`
   no hay flip posible. La app no lo instala: los usuarios de XFCE no lo tienen.
2. **Present asíncrono**: en modo `immediate` (el que usamos para que GNOME no se congele) Vulkan pide presentaciones
   asíncronas, y Present solo hace flip asíncrono si el servidor anuncia `PresentCapabilityAsync`. termux-x11 no lo
   anuncia → siempre copiaba. Ahora, con `TERMUX_X11_ASYNC_FLIP=1`, sí (parche `0002`).
3. **Bloqueo de CPU en cada flip**: al cambiar el pixmap raíz el servidor desbloqueaba el anterior y bloqueaba el
   nuevo para la CPU; con un `AHardwareBuffer` accesible por CPU, gralloc limpia la caché del búfer entero
   (`DmaManager::CleanBuffer`, 17 MB) en cada bloqueo: 98 % del hilo. Ahora los `AHardwareBuffer` exportados no
   quedan bloqueados; si la CPU los lee, `loriePrepareAccess` los bloquea solo durante ese acceso (y así además
   la caché queda sincronizada para las ventanas que no ocupan toda la pantalla).

Resultado, XFCE sin picom, glmark2 `build` por Zink a pantalla completa 3088×1440:

| | FPS | servidor X |
|---|---|---|
| punto de partida (copia, sin flip) | 277 | 100 % de un núcleo |
| copia + flip asíncrono | 720 | ~14 % (hilo que dibuja: sube el cuadro a 120 Hz) |
| **sin copias + flip asíncrono** | **776** | ~7 % hilo principal, ~14 % hilo que dibuja |

**GNOME:** gnome-shell (mutter) dibuja con Zink sobre Turnip, así que con nuestro Turnip y
`MESA_VK_WSI_SERVER_PIXMAPS=1` sus propios cuadros ya van sin copias (24 pixmaps 3088×1440 de tipo AHardwareBuffer),
y el escritorio se ve bien. Pero mutter **no deja de redirigir** las ventanas a pantalla completa (ni con
`_NET_WM_BYPASS_COMPOSITOR=1`): Present las copia con la CPU a la ventana redirigida y luego mutter compone. glmark2
dentro de GNOME: 216 (copia) / 197 (sin copias; leer un AHardwareBuffer con la CPU cuesta la limpieza de caché).

Para la sesión entera hay un gancho de pruebas: `/root/.sesion-env` (líneas `export NOMBRE=valor`) se carga en la
sesión del modo rápido, igual que `/root/.x11-env` para el servidor.

**Tanda 4, por qué GNOME copiaba:** mutter 46 solo deja pasar directa (sin redirigir) una ventana a pantalla
completa si su superficie es opaca. Con marco, la superficie es la del marco de `mutter-x11-frames`, de 32 bits
(con alfa), y no cuenta como opaca. glmark2 pide marco; los juegos (SDL, Wine) y la mayoría de apps a pantalla
completa lo quitan con `_MOTIF_WM_HINTS`. Quitándoselo a glmark2 (`xprop -id <ventana> -f _MOTIF_WM_HINTS 32c -set
_MOTIF_WM_HINTS "2, 0, 0, 0, 0"`), mutter la deja directa a los ~100 cuadros (`does_full_damage`):

| GNOME, glmark2 a pantalla completa | con marco | sin marco |
|---|---|---|
| copia | 216 | 518 |
| sin copias | 197 | **613** |

Con ventanas que sí se componen (con marco, o no a pantalla completa) el modo sin copias es ~9 % más lento: el
servidor copia el cuadro con la CPU a la ventana redirigida, y bloquear un `AHardwareBuffer` para leerlo (limpieza de
caché de gralloc) cuesta más que sincronizar el dma-buf de antes.

Siguiente:
- Lectura por CPU de los `AHardwareBuffer`: con ventanas compuestas cuesta más que el dma-heap de antes.
- Sincronización (el servidor no espera a la GPU) y posibles cortes (tearing) con el flip asíncrono: probar a mano.

**Turnip propio en la app (tanda 4):** publicado como release `turnip-propio-r1` del repo (driver, JSON y drirc de
`/opt/mesa-propio`, 3,6 MB). La app lo descarga (con sha256) al preparar la GPU, también en instalaciones ya hechas
(`turnip-setup.sh`, marca `/root/.turnip-1-done`). Sigue sin usarse por defecto; para probarlo:
`/root/.sesion-env` con `export VK_DRIVER_FILES=/opt/mesa-propio/share/vulkan/icd.d/freedreno_icd.aarch64.json
MESA_VK_WSI_SERVER_PIXMAPS=1`, y `/root/.x11-env` con `TERMUX_X11_AHB_PIXMAPS=1` y `TERMUX_X11_ASYNC_FLIP=1`. Para
una versión nueva: compilar con `compila-turnip.sh`, empaquetar esos archivos, nuevo release `turnip-propio-rN` y
cambiar URL y sha256 en `turnip-setup.sh` y el número de la marca (ahí y en `Desktop.kt`).

**Flip asíncrono activado por defecto (tanda 5).** Es casi toda la ganancia (720 de 776) y no necesita nuestro Turnip:
solo el servidor. Con el Mesa normal de lfdevs, S23, glmark2 `build`:

| | antes | ahora |
|---|---|---|
| XFCE, Vulkan (Zink) a pantalla completa | 352 | 698 |
| XFCE, OpenGL (freedreno) a pantalla completa, `vblank_mode=0` | 340 | 842 |
| XFCE, en ventana | 2056 | 2254 (igual) |
| GNOME (ventanas con marco: se siguen componiendo) | 216 | 213 (igual) |

Para desactivarlo: `TERMUX_X11_ASYNC_FLIP=0` en `/root/.x11-env`.

**Parpadeo y líneas (tanda 6).** Mirando glmark2 a ojo: parpadeo en ventanas (ya pasaba antes, con o sin flip) y
líneas horizontales a pantalla completa con el flip asíncrono. Causa: el servidor X recibe el cuadro antes de que la
GPU termine de dibujarlo. KGSL no tiene sincronización implícita, y el WSI de X11 de Mesa solo espera a la GPU en modo
`mailbox` (`x11_needs_wait_for_fences`), no en el `immediate` que usamos.

- `MESA_VK_WSI_PRESENT_MODE=mailbox` lo arregla a ojo, pero GNOME se congela para siempre en la prueba de estrés
  (ventanas abiertas y cerradas, vista de actividades) a los 13–21 ciclos. No es el refresco de Android: un reloj de
  respaldo en el servidor nunca llegó a actuar. No se averiguó dónde se cuelga (gdb no desenrolla la pila con el
  traductor).
- **Arreglo:** nuestro Turnip espera a la GPU en todos los modos (parche `mesa-ubuntu-movil.patch`; la espera va en el
  hilo de la cola de presentación). Con `immediate`: cero parpadeo en XFCE y GNOME (solo uno o dos al arrancar una
  app), mismos FPS, y 30/30 ciclos de estrés en GNOME, yendo a la pantalla de inicio de Android a mitad.
- Release `turnip-propio-r2`; la app lo descarga (marca `.turnip-2-done`), pero **no se usa por defecto** (#30):
  en uso real (Archivos + Firefox con YouTube) GNOME se congeló.

**Congelamientos de GNOME (resuelto en la tanda 7, abajo).** Síntoma: la imagen se queda quieta y el audio del video
sigue; gnome-shell espera eventos y sus hilos `WSI swapchain` (Vulkan/Zink) quedan en futex. Lo visto en S23 con
YouTube en Firefox, cuando aún se adivinaba:

| driver | FORCE_FLIP | resultado |
|---|---|---|
| lfdevs | sí | se congela (con y sin flip asíncrono) |
| lfdevs | no | no se congeló (como la 0.1.8) |
| r2 (espera a la GPU) | sí / no | se congela |
| r2 con espera limitada a 100 ms | no | se congela, y la espera nunca llegó al límite |

- gnome-shell con OpenGL nativo (kgsl) en vez de Zink: no carga Vulkan, pero las ventanas salen invisibles (kgsl no
  lee los dmabuf del servidor), como en noviembre. Resuelto en la 0.1.10: ver «GNOME con OpenGL nativo» al final.

## Tanda 7: la causa del congelamiento de GNOME

**Cómo se vio.** gdb no sirve: el kernel del S23 no deja leer la memoria de otro proceso (`/proc/<pid>/mem` da EIO,
y `PTRACE_PEEKDATA` tampoco). Dos herramientas sin depurador:

- `/proc/<pid>/task/<tid>/syscall`: en qué llamada está bloqueado cada hilo y con qué argumentos. Congelado, el hilo
  principal de gnome-shell está en `ppoll` con **1** descriptor y sin límite de tiempo (lo normal: 12, el bucle de GLib).
- `build-support/depuracion/pila.c`: con `LD_PRELOAD`, `kill -USR2 <pid>` hace que cada hilo escriba su pila
  (`backtrace` de glibc, desde dentro del proceso) en `/tmp/pila-<pid>.txt`.

**La pila congelada:** `cogl_onscreen_swap_buffers_with_damage` → `kopperGetSyncValues` (Zink) →
`xcb_wait_for_special_event` → `poll`, para siempre. En cada cuadro mutter pide el contador de vblank
(`GLX_OML_sync_control`). Zink manda `PresentNotifyMSC` y acepta solo el evento cuyo `full_sequence` coincida con
el de esa petición. Pero el servidor X marca el evento con la última petición que procesó de esa conexión. Si el
hilo de presentación de Vulkan (misma conexión) mandó otra antes, no coincide: Zink descarta su propio evento y
espera otro que nunca llega. Por eso todo lo que cambiaba el ritmo (flip, espera a la GPU, mailbox) lo hacía más o
menos frecuente. El cargador DRI3 (OpenGL nativo) hace lo mismo bien: compara un serial propio. Sigue igual en
Mesa main (2026-12).

**Arreglo:** `gpu-select.so` le oculta a gnome-shell `GLX_OML_sync_control` y `GLX_SGI_video_sync`
(`glx_extension_override`); mutter usa entonces su propio reloj y nunca entra en esa espera. Las apps las conservan.
Con eso vuelve `FORCE_FLIP` a GNOME. S23, Big Buck Bunny en Firefox: con FORCE_FLIP se congelaba en ~1 min; con el
arreglo, 8 min seguidos sin congelarse (dos veces, la segunda con el APK y la configuración por defecto).

Arreglo de verdad para Mesa (serial en `kopperGetSyncValues`): `build-support/presentacion/mesa-kopper-serial.patch`,
probado (sin él GNOME se congela en ~6 min; con él, 8 min sin congelarse). Reportado a Mesa como
issue #17148 (https://gitlab.freedesktop.org/mesa/mesa/-/issues/17148).

## Tanda 8: vsync real, r2 por defecto y Firefox con GPU

**Vsync y r2.** Con el congelamiento resuelto, ya no hace falta forzar `MESA_VK_WSI_PRESENT_MODE=immediate`: cada app
presenta en el modo que pide (GNOME, FIFO) y Vulkan vuelve a usar nuestro Turnip r2 cuando está descargado. S23,
YouTube en Firefox 8 min sin congelarse.

**El corte de imagen ("vsync apagado") era Firefox dibujando con la CPU.** Seguía con FIFO; solo en Firefox (video y
desplazar), no al mover ventanas ni en el cubo de Vulkan o glmark2. `about:support`: aceleración bloqueada,
`FEATURE_FAILURE_GLXTEST_FAILED`. Dos causas, las dos por no tener la GPU en `/dev/dri`:

- Su prueba de GPU (`/usr/lib/firefox/gfxtest glx`) empieza leyendo la lista PCI con libpci; en Android no se puede
  leer `/proc/bus/pci/devices` y libpci termina el programa. Arreglo: el traductor y PRoot dan una lista vacía.
- Pasada esa, la prueba por EGL ve un dispositivo "por software" (`MESA_ACCELERATED FALSE`,
  `FEATURE_FAILURE_SOFTWARE_GL`). Por GLX el driver responde acelerado. Arreglo: `gpu-select.so` deja a Firefox (y a
  `gfxtest`) sin proveedor EGL (`__EGL_VENDOR_LIBRARY_FILENAMES=/dev/null`) y usa WebRender por GLX.

Resultado: WebRender por GPU, sin cortes al ver video ni al desplazar, y el video a pantalla completa más fluido.
Cualquier otro programa que lea la lista PCI también deja de morir ahí.

Prueba a ojo en el teléfono: `bash ~/prueba-parpadeo.sh immediate propio` (copiar `build-support/presentacion/prueba-parpadeo.sh`; Vulkan a pantalla completa, OpenGL a
pantalla completa, Vulkan en ventana).

## Plan original: llevarlo al servidor X y a Mesa

- **Servidor X:** crear los pixmaps de las ventanas que se presentan como `AHardwareBuffer` y entregar su dma-buf por
  DRI3 (`fds_from_pixmap`, que nuestro parche ya implementa con memoria de `dma_heap`). Al presentar, el *flip* de un
  búfer de tipo `AHardwareBuffer` ya es sin copias en termux-x11.
- **Mesa (compilación propia):** que el WSI de Vulkan para X11 cree las imágenes de la cadena pidiéndole los pixmaps
  al servidor (`CreatePixmap` + `DRI3BuffersFromPixmap`) e importando su dma-buf, en vez de reservarlas él. Cubre
  GNOME (Zink) y, más adelante, DXVK.
- **Sincronización:** el servidor no debe mostrar un búfer hasta que la GPU termine de dibujarlo (vallas de Present o
  esperar en el cliente).

## GNOME con OpenGL nativo (0.1.10)

gnome-shell deja Zink y compone con freedreno sobre KGSL, como las apps. Hacían falta tres cosas:

1. **Importar dma-buf.** freedreno con KGSL no importa los `dma-buf` del servidor X salvo con
   `FD_KGSL_ENABLE_DMABUF=1` (`fd_kgsl_dmabuf_enabled()` en `freedreno_screen.c`). Sin eso, `texture_from_pixmap`
   da texturas vacías: las "ventanas invisibles" de noviembre.
2. **Altura a múltiplo de 4.** El layout lineal de freedreno redondea la altura de la última capa a 4 filas (la GPU
   lee en bloques de 16x4) y rechaza importar un búfer más chico (`invalid size (2854656 vs 2850816)`, visible con
   `FD_MESA_DEBUG=layout`). termux-x11 reservaba la altura justa: con alturas impares la importación fallaba sin
   error y GNOME mostraba la imagen vieja de la ventana (contenido corrido, esquinas con muescas) o negro, y
   parpadeaba en cada redibujo. Arreglo en el parche 0001 (`LorieBuffer_convert`). Prueba con pixmaps de 640x480,
   1003x707, 757x640 y 1601x999, de 24 y 32 bits, enlazando y repintando: 16 fallos antes, 0 después.
3. **Ritmo.** Con `GLX_OML_sync_control`, `GLX_SGI_video_sync` y `GLX_INTEL_swap_event`, mutter consulta el contador
   de refrescos ~330 veces/s y presenta ~163 cuadros/s desparejos en 120 Hz. Sin ellas presenta 119-120 por flip.
   Los cuadros se contaron con `PresentCompleteNotify` sobre la ventana de superposición de Composite (solo
   `kind=PIXMAP`).

S23 Ultra, glmark2 en ventana dentro de GNOME: **781 con Zink → 1234 con OpenGL nativo**. 8 min de YouTube +
glmark2 sin ningún segundo sin cuadros.

## GNOME sin copiar su cuadro final (0.1.11)

Con GNOME en OpenGL nativo quedaban tres copias con la CPU por cada cuadro de una app en ventana. Perfil del
servidor X (S23 Ultra, glmark2 en ventana de 1200x700, 1559 FPS, servidor X al 143 %):

| Copia | Dónde | Peso |
|---|---|---|
| 1. Subir el cuadro de GNOME a la GPU de Android | `uploadDamagedRows` del renderer (`glTexSubImage2D`): el búfer de gnome-shell es dma-heap (`LORIEBUFFER_FD`) | 42 % |
| 2. Cuadro de la app → su ventana | Present copia con pixman (`src_8888_8888`) | 24 % |
| 3. Ventana → marco de mutter | `compPaintChildrenToWindow` (ventana de 24 bits dentro del marco de 32) con pixman (`src_x888_8888`) | 21 % |

**La copia 1, fuera.** El OpenGL de Android no importa dma-buf, solo `AHardwareBuffer`. Así que la memoria tiene que
reservarla el servidor: nuestro parche al cargador DRI3 de Mesa ([`mesa-gl-servidor.patch`](../build-support/presentacion/mesa-gl-servidor.patch),
el equivalente para OpenGL del de Vulkan) pide un pixmap al servidor (`CreatePixmap` + `DRI3BuffersFromPixmap`) y lo
importa como búfer de dibujo. Con `TERMUX_X11_AHB_PIXMAPS=1`, termux-x11 los entrega como `AHardwareBuffer` y el flip
los muestra sin copias. Los pixmaps de ventanas (Composite) se quedan en dma-heap: el servidor los copia con la CPU,
y leer un `AHardwareBuffer` con la CPU es ~9 % más lento (tanda 4).

**Solo para gnome-shell.** Nuestra compilación (freedreno + GLX, sin EGL ni Vulkan) vive en `/opt/mesa-propio-gl`.
glibc solo lee `LD_LIBRARY_PATH` al arrancar, así que `gpu-select.so` relanza gnome-shell una vez con esa ruta y
`MESA_DRI3_SERVER_PIXMAPS=1`, y en el segundo arranque restaura la ruta original: lo que abre GNOME
(`mutter-x11-frames`, las apps) carga el Mesa del sistema. Probar a mano:
`LD_LIBRARY_PATH=/opt/mesa-propio-gl/lib/aarch64-linux-gnu MESA_DRI3_SERVER_PIXMAPS=1 programa`.

| S23 Ultra, glmark2 en ventana | Mesa de lfdevs | OpenGL propio |
|---|---|---|
| glmark2 | 1559 FPS | 1833-2169 FPS |
| Servidor X | 143 % | 97-99 % |
| gnome-shell | 24 % | 23-24 % |
| Subida del cuadro de GNOME | 42 % | 0,5 % |

Lo que queda en el servidor son las copias 2 y 3 (47 % + 35 % de su tiempo). Para sacarlas, el servidor tendría que
copiar con la GPU (los ganchos de EXA hoy no hacen nada y todo cae en pixman), con los cuadros de las apps y las
ventanas en `AHardwareBuffer`.

## Copias de ventanas con la GPU (0.1.12)

Las copias 2 y 3 de la tabla anterior las hacía pixman porque los ganchos de EXA de termux-x11 no hacían nada. El
parche [0003](../third_party/patches/termux-x11/0003-copias-gpu.patch) los implementa (`TERMUX_X11_GPU_COPY=1`, que la
app pone por defecto):

- **Contexto GLES propio en el hilo del servidor** (`gpucopy.c`, en el parche;
  aparte porque las cabeceras de GLES chocan con las de OpenGL de escritorio de `glxserver.h`). Cada `AHardwareBuffer`
  se usa como `EGLImage` → textura → framebuffer, y la copia es un `glBlitFramebuffer`.
- **Solo entre `AHardwareBuffer`**, porque el OpenGL de Android no importa dma-buf. `PrepareCopy` acepta copias de 24
  bits con `GXcopy`; `PrepareComposite`, `PictOpSrc` (u `Over` con origen opaco) de `x8r8g8b8` a `a8r8g8b8`/`x8r8g8b8`
  sin máscara ni transformación: justo lo que hace `compPaintChildrenToWindow`. Lo demás sigue con pixman.
- **La ventana pasa a `AHardwareBuffer` la primera vez que recibe un cuadro de la GPU**; las que dibuja la CPU se
  quedan como estaban hasta que mutter las importa.
- **Alfa:** en RGBX la GPU no escribe el cuarto byte y el marco de mutter salía transparente (el fondo negro de la app
  se sumaba al escritorio). Los pixmaps de 32 bits pasan a RGBA, que tiene el mismo orden de bytes.
- **Sincronización:** KGSL no tiene sincronización implícita. Si el destino lo lee mutter con su GPU (está exportado),
  `glFinish` al terminar la tanda de copias; si no, `glFlush`, y el `WaitMarker` de EXA espera antes de que lo toque
  la CPU.
- **Altura a múltiplo de 4** también en los `AHardwareBuffer` (mismo margen que exige Mesa en dma-heap).

Para que las apps dibujen en búferes del servidor, nuestro OpenGL dejó de ser solo para gnome-shell: desde
`gl-propio-r2` es un *vendor* aparte de glvnd (`-Dglvnd-vendor-name=propio`, con GLX, EGL y GLES) con su propia
`libgallium-…-propio.so`, así que convive con el Mesa del sistema en el mismo proceso. `gpu-select.so` lo elige en
gnome-shell y en lo que tenga `GNOME` en `XDG_CURRENT_DESKTOP`, sin relanzar nada:
`__GLX_VENDOR_LIBRARY_NAME=propio`, `__EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/ubuntu-movil/50_propio.json` (fuera de
`egl_vendor.d`, para que glvnd no lo cargue en todos los programas), `MESA_DRI3_SERVER_PIXMAPS=1` y
`FD_KGSL_ENABLE_DMABUF=1`. En XFCE no: sin compositor el cuadro va directo a la pantalla, que no copia la GPU.

S23 Ultra, glmark2 en ventana de 1200x700 dentro de GNOME:

| | 0.1.11 | Copias con GPU |
|---|---|---|
| Servidor X, a 120 Hz (`vblank_mode=3`) | 58 % | 35 % |
| Servidor X, sin límite | 97 % | 40 % |
| glmark2, sin límite | ~1950 FPS | ~1400 FPS |
| Servidor X con la terminal escupiendo texto | 25 % | 26 % |

Al ritmo de la pantalla ahorra el 40 % del servidor X sin perder cuadros. Sin límite, glmark2 baja porque el servidor
espera la copia de cada cuadro que lee mutter y la GPU alterna tres contextos. Con la terminal no cambia nada: lo que
pesa ahí es dibujar el texto (glifos de XRender con `over_n_8888_8888_ca`), no copiar ventanas. Probado además con
Nautilus (GTK4 por EGL) y VS Code (Electron, ANGLE por GLX). Firefox (WebRender por GLX) dejaba basura en la ventana
con su redibujado parcial, aun devolviendo edad 0 del búfer: `gpu-select` le oculta `GLX_EXT_buffer_age` y dibuja
cuadros enteros. La causa no está aislada.
