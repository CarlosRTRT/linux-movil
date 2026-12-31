# Ubuntu Móvil

**Un escritorio Linux completo dentro de tu teléfono Android: Ubuntu (GNOME o XFCE) y Kali Linux, con aceleración por GPU, en una sola app y sin root.**

![Ubuntu GNOME en el teléfono, con Firefox y la terminal](docs/img/gnome-firefox.jpg)

La idea nació de **Samsung DeX**: conectar el teléfono a un monitor, un teclado y un ratón y tener una PC Linux de verdad para trabajar desde ahí, sin cargar una laptop. Funciona igual en la pantalla del teléfono.

> **Estado: versión 0.1.13, temprana.** Probada en un Galaxy S23 Ultra (Adreno 740). **La aceleración por GPU es solo para Adreno** (procesadores Snapdragon); en otras GPU la app usa la CPU (probado en un Xiaomi con MediaTek y GPU Mali). Ver [Compatibilidad](#compatibilidad). Incluye un **[modo rápido experimental](#modo-rápido-el-traductor-sin-proot)** que ejecuta el escritorio sin PRoot y **[GNOME en Wayland](#gnome-en-wayland-experimental)**, sin servidor X.

<details>
<summary><b>English summary</b></summary>

Ubuntu Móvil is an Android app that runs a full Linux desktop (Ubuntu GNOME, Ubuntu XFCE or Kali Linux) on your phone: one app, no root, GPU-accelerated through the Adreno GPU (Mesa freedreno/Turnip), with its own embedded X server (a patched termux-x11) and PRoot as the container. Built for Samsung DeX use. An experimental fast mode runs the desktop without PRoot: an own seccomp-based syscall translator (no ptrace, no root) traps only path syscalls and translates them in-process, with each distro's glibc unmodified (5x faster process spawning, ~20x faster file access; details in [docs/sin-proot.md](docs/sin-proot.md)). GPU acceleration currently works only on Qualcomm Adreno GPUs (tested on an Adreno 740, Galaxy S23 Ultra); other GPUs fall back to CPU rendering (tested on a MediaTek/Mali phone). An experimental Wayland mode runs GNOME without any X server: mutter runs headless and, with a small patch, renders straight into Android hardware buffers that the app presents (1 % idle CPU vs 10 % on X11, 120 Hz; details in [docs/wayland.md](docs/wayland.md)). While debugging GNOME freezes we found a Zink bug in Mesa, reported as [mesa/mesa#17148](https://gitlab.freedesktop.org/mesa/mesa/-/issues/17148). The app itself is in Spanish; the installed systems follow the phone's language. Download the signed APK from [Releases](https://github.com/CarlosRTRT/linux-movil/releases). Technical details are in the sections below (in Spanish). Issues and pull requests are very welcome, especially test reports on other phones and GPUs.
</details>

## Qué incluye

- **Tres escritorios** para elegir: Ubuntu GNOME, Ubuntu XFCE y Kali Linux (XFCE). Kali va en un sistema aparte del de Ubuntu.
- **GPU del teléfono**: el escritorio y las apps 3D se dibujan con la Adreno. En glmark2 se pasa de ~5 FPS por CPU a ~270–280 FPS en ventana, y a pantalla completa hasta ~700–840 FPS (los cuadros van directo a la pantalla, sin copias). Firefox también dibuja con la GPU (WebRender), con vsync y sin cortes de imagen.
- **Arranque rápido**: XFCE en ~1 s y GNOME en ~4 s (empezó tardando casi un minuto).
- **Modo rápido (experimental)**: el escritorio corre sin PRoot, con un traductor propio de llamadas al sistema. Lanzar procesos es ~5 veces más rápido y trabajar con archivos ~20 veces; funcionan Firefox, VS Code, compiladores, binarios estáticos y programas en Go. En los tres escritorios. Ver [Modo rápido](#modo-rápido-el-traductor-sin-proot).
- **Una sola app**: lleva su propio servidor X; no necesitas instalar Termux ni Termux:X11.
- **GNOME en Wayland (experimental)**: GNOME sin servidor X, dibujado por la GPU directo en la pantalla de Android, a 120 Hz y con un teclado en pantalla propio. En reposo usa 1 % de CPU (10 % en X11) y 40 % menos memoria. Ver [GNOME en Wayland](#gnome-en-wayland-experimental).
- **Programas de Windows (experimental)**: abre archivos `.exe` y juegos de Direct3D 8 a 11 con doble toque, con Wine y la GPU. Ver [Programas de Windows](#programas-de-windows-experimental).
- **Firefox** oficial de Mozilla, usuario normal con `sudo` sin contraseña.
- **Sonido** por el altavoz o los auriculares del teléfono, también en modo rápido.
- **En español**, con la zona horaria, la hora (12/24 h) y el idioma del teléfono.
- **Todo automático**: al pulsar «Instalar y empezar» se descarga, verifica e instala el sistema, el escritorio, la GPU, Firefox y el idioma.
- **Control**: botón «Detener» en la notificación y «Empezar de cero» para borrar un sistema y reinstalarlo si algo se rompe.

| | |
|---|---|
| ![Kali Linux](docs/img/kali.jpg) | ![La app con los tres sistemas](docs/img/app.jpg) |
| Kali Linux | La app: elegir sistema, iniciar, detener y empezar de cero |

![Kali con la GPU Adreno 740](docs/img/kali-gpu.jpg)

*Kali Linux ejecutando glmark2: `GL_RENDERER: FD740` es la GPU del teléfono.*

![GNOME con la GPU Adreno 740](docs/img/gnome-gpu.jpg)

*Ubuntu GNOME dibujado por la GPU: 866 FPS en la prueba `build` de glmark2.*

![Ubuntu XFCE](docs/img/xfce.jpg)

*Ubuntu XFCE, la opción más ligera.*

## Compatibilidad

| Requisito | Detalle |
|---|---|
| **GPU** | **Adreno (Snapdragon).** Probado con éxito en la **Adreno 740** (Galaxy S23 Ultra, Android 17). Con otra GPU (Mali, PowerVR, Xclipse…) la app lo detecta y dibuja con la CPU (`llvmpipe`): es más lento, pero funciona. Probado en un **Xiaomi con MediaTek Helio G99 (Mali-G57, Android 14)**: XFCE, Firefox y video van bien. Para esos teléfonos se recomienda XFCE. La pantalla principal indica qué GPU se detectó. |
| Procesador | ARM de 64 bits (`arm64-v8a`). |
| Android | 8.0 o superior (`minSdk 26`). |
| Espacio | ~4 GB por sistema (Ubuntu y Kali se instalan por separado). |
| Memoria | XFCE es ligero; para GNOME con Firefox se recomiendan 8 GB o más. |
| Internet | En la primera instalación (de 1 a 2 GB de descarga). |

### Un ajuste de Android que necesitas (Android 12 o superior)

Android limita los procesos «fantasma» (hijos de una app) a unos 32 y cierra el resto; un escritorio Linux usa muchos más, y la sesión se cerraría sola. La app lo detecta y, si falta el ajuste, muestra un aviso con estos pasos. Desactiva ese límite:

- **Android 14 o superior:** *Ajustes → Opciones de desarrollador → «Desactivar restricciones de procesos secundarios»*.
- **Android 12 y 13:** por USB, con `adb`:
  ```
  adb shell device_config put activity_manager max_phantom_processes 2147483647
  adb shell settings put global settings_enable_monitor_phantom_procs false
  ```

## Instalación

1. Descarga el APK más reciente (`ubuntu-movil-X.Y.Z.apk`) de [Releases](https://github.com/CarlosRTRT/linux-movil/releases) e instálalo (permite instalar apps de origen desconocido).
2. Abre la app, elige el escritorio y pulsa **Instalar y empezar**. La primera vez tarda de 5 a 20 minutos; usa Wi-Fi.
3. En el escritorio: toca para hacer clic, mantén pulsado para el clic derecho, **atrás** abre el teclado y **tres dedos hacia abajo** muestran la barra de teclas (Esc, Ctrl, Alt…).
4. Para volver a la app usa el botón de inicio o recientes. Para apagar todo, **Detener** en la app o en la notificación.

Con **GNOME en Wayland** el escritorio recibe los toques como una pantalla táctil, el botón **⌨** abre el teclado y **atrás** lo oculta o vuelve a la app.

**Verifica el APK** (SHA-256 del certificado de firma): `41:AF:5D:95:B3:5E:3F:82:15:6B:06:48:8B:61:A6:FF:C1:4D:36:1F:B3:2A:59:09:9E:F7:C6:4C:62:9C:36:4D`

## Cómo funciona

```
┌──────────────────────────── App Android (Kotlin + Compose) ────────────────────────────┐
│  Servicio en primer plano ──► PRoot ──► Ubuntu / Kali (rootfs en filesDir)             │
│                                          ├─ escritorio (GNOME / XFCE) como «usuario»   │
│                                          └─ Mesa (freedreno / Turnip) ──► /dev/kgsl-3d0 │
│  Servidor X (termux-x11 modificado, vía app_process) ◄── DISPLAY=:0 ── apps X11        │
│  Pantalla del escritorio (Activity de termux-x11) ◄── buffers por DRI3 (dma-buf)       │
└────────────────────────────────────────────────────────────────────────────────────────┘
```

### El contenedor: PRoot sin root

Sin root no se puede hacer `chroot`, así que se usa **PRoot** (de Termux), que emula `chroot` y los montajes con `ptrace`.

- Los binarios de PRoot viajan como `libproot.so`, `libproot-loader.so`, `libtalloc.so` y `libandroid-shmem.so` dentro de `jniLibs/` (con `extractNativeLibs=true`): Android solo deja ejecutar archivos desde `nativeLibraryDir`. PRoot pide `libtalloc.so.2`, así que se crea un enlace simbólico en cada arranque (la ruta cambia con cada actualización).
- Opciones: `-0 --link2symlink --kill-on-exit --sysvipc -L`, con `/dev`, `/proc` y `/sys` enlazados. Android prohíbe los *hardlinks*, así que al extraer el sistema se copian.
- **`/proc/cpuinfo` falso** con `CPU part 0xd0b` (Cortex-A76): en los Snapdragon 8 Gen 2 o más recientes LLVM elige instrucciones SVE que el chip trae apagadas y GNOME moría con `SIGILL`. También se simulan los `/proc` que Android no deja leer (`stat`, `uptime`, `loadavg`…), `/dev/shm` sale de `filesDir` y `/sys/fs/selinux` está vacío.
- Se mantiene la aceleración **seccomp** de PRoot: sin ella todo va ~2 veces más lento (medido).
- El sistema se descarga y **se verifica con la suma SHA-256 oficial** de Ubuntu o de Kali, y se extrae en Kotlin (Apache Commons Compress) rechazando rutas que se salgan de su carpeta. El borrado de un sistema no sigue enlaces simbólicos (uno que apunte a `/sdcard` no puede arrastrar tus archivos).
- Un **servicio en primer plano** (`specialUse`) evita que Android congele la app (con la app «en caché», el servidor X se paraba). «Detener» termina todos los procesos del `uid` de la app.

### Modo rápido: el traductor (sin PRoot)

PRoot es lento porque detiene el programa en cada llamada al sistema (`ptrace`). Con el interruptor **«Modo rápido (experimental)»**, el escritorio corre a través de un **traductor propio**, [`libtraductor.so`](build-support/traductor/traductor.c): un binario estático de ~70 KB, sin libc, que no usa `ptrace` ni root.

- Instala su propio **filtro seccomp**, que atrapa (con `SIGSYS`) solo las llamadas que llevan rutas. Su manejador las traduce a la carpeta del sistema y las repite. Las demás llamadas pasan sin coste.
- **Emula las llamadas que bloquea Android** (`set_robust_list`, `rseq`, `accept`, las de credenciales…): la glibc de Ubuntu y la de Kali funcionan **sin modificarlas**. También rehace `/proc/net/tcp`, que Android no deja leer: `lsof` y `netstat` muestran las conexiones de Ubuntu (Android 12 o posterior).
- **Carga él mismo cada programa** y su `ld.so`; un `execve` atrapado vuelve a pasar por el traductor.
- Resuelve los **enlaces simbólicos absolutos** solo cuando una llamada falla (no siempre, como PRoot) y copia los enlaces duros que Android rechaza.
- Lo que necesita root sigue con PRoot: `start.sh` prepara la sesión con PRoot y **`sudo`** pasa las órdenes a un servidor que las ejecuta con PRoot sobre la misma terminal (`sudo apt install` funciona).

| S23 Ultra, app en primer plano | PRoot | modo rápido |
|---|---|---|
| un `stat` | 88 µs | ~3 µs |
| lanzar 200 procesos | 1,3 s | 0,24 s |
| recorrer 5 700 archivos (`ls -R`) | 0,62 s | 0,03 s |
| arrancar XFCE / Firefox | ~1,4 s / ~2,5 s | ~0,6 s / ~1,2 s |

Todo el proceso —qué restricciones tiene Android, cada problema encontrado y cómo se resolvió, y cómo medir sin engañarse— está en **[docs/sin-proot.md](docs/sin-proot.md)**.

### El servidor X: termux-x11 integrado y parcheado

[termux-x11](https://github.com/termux/termux-x11) está como submódulo (`third_party/termux-x11`) y se compila como el módulo `:lorie`.

- El servidor X se lanza con `app_process` y un `CLASSPATH` con una copia del APK que solo lleva los `.dex` (`XServerMain` carga `libXlorie.so`); la pantalla es la `Activity` de termux-x11 dentro de nuestra app. No hace falta la app Termux:X11.
- Corre **sin MIT-SHM**: la memoria compartida SysV que crean las apps dentro de PRoot no es legible por el servidor (está fuera de PRoot) y los compositores mostraban ventanas vacías.
- **Parche propio** ([`third_party/patches/termux-x11/0001-dri3-exportar-pixmaps.patch`](third_party/patches/termux-x11/0001-dri3-exportar-pixmaps.patch)): termux-x11 no implementaba `fds_from_pixmap` de DRI3 ([termux-x11#841](https://github.com/termux/termux-x11/issues/841)), así que los compositores GL (mutter, picom, KWin) recibían texturas vacías. El parche pasa el *pixmap* de la ventana a memoria de `/dev/dma_heap/system` —la que importa el Mesa de la Adreno—, con filas alineadas y la altura redondeada a 4 filas (sin ese margen el OpenGL nativo rechaza la importación sin avisar y la ventana sale vieja o negra), lo exporta como `dma-buf` lineal y sincroniza la caché con `DMA_BUF_IOCTL_SYNC` en cada acceso de la CPU. La idea parte del parche 0015 de [udroid-app](https://github.com/RandomCoderOrg/udroid-app) (MIT), reescrito a medida. Gradle lo aplica solo al submódulo antes de compilar.

### GNOME en Wayland (experimental)

Con el interruptor **«GNOME en Wayland (experimental)»** (requiere GNOME, el modo rápido y una Adreno) no hay servidor X: GNOME usa su propio compositor, mutter, sin pantalla real (`gnome-shell --wayland --headless --virtual-monitor`), y las apps de GNOME le hablan Wayland directamente.

```
gnome-shell (mutter, monitor virtual WxH@120) ──► AHardwareBuffers de la app ──► SurfaceControl (WaylandActivity)
        ▲                                                                                  │
        └──────────── toques, teclas y ratón (RemoteDesktop por D-Bus, vía puente) ◄────────┘
```

- **Sin copias:** un parche pequeño a `libmutter` ([`mutter-buferes-app.patch`](build-support/wayland/mutter-buferes-app.patch)) hace que mutter dibuje su monitor virtual directo en búferes que reserva la app; Android los muestra tal cual. La sesión descarga el mutter parchado de la versión de Ubuntu instalada (release [`mutter-propio`](https://github.com/CarlosRTRT/linux-movil/releases/tag/mutter-propio)); sin él, los cuadros llegan por PipeWire con una copia.
- **`puente`** ([`puente.c`](build-support/wayland/puente.c)) abre la sesión de escritorio remoto de mutter, entrega los cuadros a la app e inyecta la entrada.
- El monitor virtual va a la **frecuencia máxima de la pantalla** (120 Hz en el S23 Ultra) y a su resolución.
- **Apps solo de X11** por Xwayland, que mutter arranca solo, con OpenGL por la Adreno: un Xwayland parchado que la sesión descarga usa glamor sobre `/dev/kgsl-3d0` (glmark2 por X11: ~1600 FPS, contra ~290 con la CPU).
- **Teclado en pantalla propio** ([`Teclado.kt`](app/src/main/java/com/coddily/ubuntu/Teclado.kt)) que flota encima sin mover la vista; escribe ñ, tildes, ¿ ¡ y € (la sesión usa la distribución `us+altgr-intl`).

| S23 Ultra, GNOME | X11 | Wayland |
|---|---|---|
| CPU en reposo | 10 % | 1 % |
| Memoria (PSS) | 450 MB | 278 MB |
| glmark2 terrain | 307 FPS · 108 % CPU | 337 FPS · 39 % CPU |

Arquitectura, mediciones y pendientes: **[docs/wayland.md](docs/wayland.md)**.

### Programas de Windows (experimental)

El interruptor **«Programas de Windows (experimental)»** (requiere Ubuntu, el modo rápido y una Adreno) instala en el próximo arranque del escritorio, con [`wine-setup.sh`](app/src/main/assets/wine-setup.sh):

- [Hangover](https://github.com/AndreRH/hangover) 12.0-rc3: Wine compilado para ARM, que solo traduce el código del programa y no el de Windows: Box64 para programas de 32 bits y FEX para los de 64.
- [DXVK](https://github.com/doitsujin/dxvk) 3.2.1: Direct3D 8 a 11 sobre Vulkan (nuestro Turnip).

Después, un `.exe` o `.msi` se abre con doble toque en Archivos, o con `wine programa.exe` en la terminal. La primera vez se prepara la carpeta de Windows (`~/.wine`), que tarda un poco. Si se desactiva el interruptor se quita Wine, pero `~/.wine`, con los programas instalados, se conserva.

En el S23 Ultra, Unigine Valley (Direct3D 11) va a 27–40 FPS. Sin probar: Direct3D 12, mandos y juegos comerciales.

### La GPU

- **Mesa para contenedores Android** ([lfdevs/mesa-for-android-container](https://github.com/lfdevs/mesa-for-android-container)): `freedreno` (OpenGL nativo sobre KGSL) y `Turnip` (Vulkan). Una compilación para Ubuntu 24.04 y otra para Debian testing (la base de Kali). Se descarga al instalar, se verifica su SHA-256 y se **retiene** (`apt-mark hold`) para que una actualización del sistema no la pise.
- **Compresión UBWC solo en Wayland:** en las otras pantallas hacía parpadear la pantalla (en la 740 y en la 644 con GNOME); con `FD_MESA_DEBUG=noubwc TU_DEBUG=noubwc` va estable al mismo ritmo (lfdevs/mesa-for-android-container#99). En Wayland `gnome-shell` comprime sin parpadear y, en las Adreno 7xx, también lo que abre: en la S23 Ultra los programas 3D dan de un 12 a un 67 % más de FPS en glmark2 ([medidas](docs/wayland.md#ubwc-en-gnome-shell)).
- **El fondo de GNOME se iba a negro con un programa 3D en ventana (hasta la 0.1.16).** Las Adreno 7xx tienen un ajuste global de la compresión (la «pista» de UBWC, bit 18 de `TPL1_DBG_ECO_CNTL1`) que debe ser igual en todos los drivers. El de Android en el S23 Ultra lo enciende y Mesa, en la 740, lo apaga: después de cada cuadro de Android, la GPU leía negras las texturas de GNOME. Mesa no puede saber cuál usa Android, pero la GPU sí: `gpu-select.so` lee el registro al arrancar GNOME y le pasa el mismo valor a Mesa (`FD_DEV_FEATURES`). Detalles en [docs/wayland.md](docs/wayland.md#ubwc-en-gnome-shell).
- **GNOME compone con el OpenGL nativo** (`kgsl`), igual que las apps. Hasta la 0.1.9 usaba Zink (OpenGL sobre el Vulkan de Turnip) porque con `kgsl` las ventanas salían vacías: `kgsl` solo importa los `dma-buf` del servidor X con `FD_KGSL_ENABLE_DMABUF=1`, y además exige la altura redondeada a 4 filas (ver el parche de arriba). Con los dos arreglos, glmark2 en ventana pasa de 781 a 1234 y GNOME sigue presentando 119-120 cuadros/s en 120 Hz. Lo ajusta por proceso [`gpu-select.so`](build-support/rootfs/gpu-select.c), una librería de 4 KB cargada con `LD_PRELOAD`: a `gnome-shell` le activa la importación y le oculta `GLX_OML_sync_control`, `GLX_SGI_video_sync` y `GLX_INTEL_swap_event` (con ellas mutter consulta el contador de refrescos ~330 veces/s y presenta a un ritmo desparejo).
- **El congelamiento de GNOME (hasta la 0.1.9, con Zink) era un fallo de Zink en Mesa.** Con un video, la imagen se quedaba quieta para siempre y el audio seguía. En cada cuadro mutter pregunta el contador de refrescos (`GLX_OML_sync_control`); Zink (`kopperGetSyncValues`) manda la petición al servidor X y solo acepta la respuesta que traiga el número de secuencia de esa petición. Pero el servidor marca sus respuestas con la última petición que procesó, y el hilo de presentación de Vulkan comparte esa conexión: si se cuela una petición suya, Zink descarta su propia respuesta y espera para siempre. Lo correcto es comparar un serial propio, como hace el OpenGL nativo (DRI3). Se encontró con una herramienta propia que hace que cada hilo escriba su pila ([`pila.c`](build-support/depuracion/pila.c)), porque en el S23 gdb no puede leer la memoria de otro proceso. **Arreglo en la app:** a `gnome-shell` se le ocultan `GLX_OML_sync_control` y `GLX_SGI_video_sync`, y mutter usa su propio reloj. **Reportado a Mesa** como [mesa/mesa#17148](https://gitlab.freedesktop.org/mesa/mesa/-/issues/17148), con la prueba: sin el arreglo se congela a los ~6 min de YouTube; comparando un serial, 8 min sin congelarse ([parche y detalles](build-support/presentacion/mesa-kopper-serial.md)).
- **Firefox con GPU:** su prueba de arranque de la GPU fallaba y dibujaba todo con la CPU, con cortes de imagen al ver video y al desplazar. Ver «Arreglos para que todo funcione en un contenedor».
- **Vsync real:** Vulkan presenta en el modo que pide cada app (FIFO, con vsync, si no pide otro). Antes se forzaba `immediate` por el congelamiento de arriba.
- **Nuestro Turnip (r2):** en KGSL no hay sincronización implícita, así que el servidor X podía mostrar cuadros a medio dibujar (parpadeo en ventanas, líneas a pantalla completa). Nuestra compilación de Turnip espera a la GPU antes de presentar cada cuadro. La app la descarga sola la primera vez (verificando su SHA-256) y la usa en Vulkan y en Zink. Cómo se compila: [`compila-turnip.sh`](build-support/presentacion/compila-turnip.sh).
- **Nuestro OpenGL para GNOME (r2):** ni el cuadro final de GNOME ni los de las apps se copian con la CPU. Con el Mesa normal, cada programa dibujaba en memoria propia y el servidor X la copiaba (a la ventana, al marco, a la GPU de Android). Nuestra compilación de freedreno ([`mesa-gl-servidor.patch`](build-support/presentacion/mesa-gl-servidor.patch)) le pide los búferes al servidor X, que los crea como `AHardwareBuffer`: Android muestra el de GNOME tal cual, y el servidor copia los de las apps a sus ventanas con la GPU. Es un *vendor* aparte de glvnd (`propio`, con GLX y EGL) que convive con el Mesa del sistema; `gpu-select.so` lo elige para gnome-shell y las apps de GNOME (en XFCE no). S23 Ultra, glmark2 en ventana dentro de GNOME: de 1559 a ~2040 FPS con r1, y el servidor X de 58 % a 35 % de CPU a 120 Hz con r2. La app lo descarga sola (verificando su SHA-256). Cómo se compila: [`compila-gl.sh`](build-support/presentacion/compila-gl.sh).
- **Presentación sin copias:** termux-x11 muestra directamente los búferes a pantalla completa que entrega Mesa (`TERMUX_X11_FORCE_FLIP=1`), también cuando la app no espera al refresco (flip asíncrono), y los *pixmaps* del servidor viven en `AHardwareBuffer`, que Android muestra sin copiarlos. XFCE a pantalla completa en glmark2: de 277 a ~720 FPS, y el servidor X de un núcleo al 100 % a ~14 %. Todo el proceso, con las mediciones: [docs/presentacion-sin-copias.md](docs/presentacion-sin-copias.md).
- Comando `gpu <programa>` para lanzar algo con la GPU a mano.
- Respaldo **VNC** (Xtigervnc + noVNC en un `WebView`) y **virgl** para 3D, si el servidor X integrado no arranca.

### Arreglos para que todo funcione en un contenedor

| Problema | Causa | Solución |
|---|---|---|
| GNOME tardaba ~56 s | Servicios que no existen sin systemd (UPower, PackageKit, colord, AccountsService, UDisks2) hacían esperar 25 s a que caducara cada activación de D-Bus | Se desactivan sus archivos de activación: **4 s** |
| `dbus-daemon` fallaba | Intenta soltar privilegios, que Android no permite | Copia de la configuración sin `<user>` |
| Firefox moría al abrir | `MOZ_RELEASE_ASSERT(mHandle.IsValid() && mMapping.IsValid())`: no puede sellar su memoria compartida en PRoot | `MOZ_SHM_NO_SEALS=1` y, como consecuencia, `MOZ_DISABLE_CONTENT_SANDBOX=1` (igual que proot-distro) |
| Firefox (Ubuntu) es un *snap* | `snap` no funciona sin systemd | Repositorio APT oficial de Mozilla, comprobando la huella de la clave |
| Firefox dibujaba con la CPU (cortes de imagen) | Su prueba de GPU (`gfxtest`) lee la lista PCI con libpci; Android no deja leer `/proc/bus/pci/devices` y libpci termina el programa. Pasado eso, la prueba por EGL ve un dispositivo «por software» (Mesa no encuentra la Adreno en `/dev/dri`) | El traductor y PRoot dan una lista PCI vacía, y `gpu-select.so` deja a Firefox sin EGL: por GLX la Adreno sale acelerada y Firefox usa WebRender por GPU |
| Sesión de Kali se caía | `glycin` (íconos de GTK) aísla sus cargadores con `bubblewrap`, que necesita *user namespaces* que PRoot no da | `bwrap` reemplazado por uno que ejecuta el cargador sin aislamiento |
| Fondo de Kali negro | Su configuración vieja (`monitor0..4`) no se migra al monitor `builtin` | Se agrega la entrada del monitor |
| Todo diminuto a 3088×1440 | XFCE usa escala 1 | `WindowScalingFactor=2` y tema HiDPI si el escritorio mide ≥ 2500 px |
| Toques cercanos fallaban (VNC) | noVNC «pega» un toque al anterior si cae a menos de 50 px | Umbral de doble toque ajustado |

### El sonido

PulseAudio corre dentro del sistema con una única salida, «Android» (`module-pipe-sink`), que escribe el audio (PCM de 16 bits, 48 kHz, estéreo) en la tubería `/tmp/.audio-pipe`. La app la lee y la reproduce con `AudioTrack` ([`Audio.kt`](app/src/main/java/com/coddily/ubuntu/Audio.kt)). PulseAudio también escribe el silencio: tras 1 s seguido, la pista de Android se pausa para no gastar batería. Va sin memoria compartida (`--disable-shm`), que entre procesos de PRoot no funciona bien. Se instala solo en el primer arranque ([`audio-setup.sh`](app/src/main/assets/audio-setup.sh)). En modo rápido, PulseAudio corre a través del traductor igual que el resto de la sesión.

### El usuario, el idioma y la hora

La sesión corre como `usuario` (con `sudo` sin contraseña) mediante `runuser`: GNOME, Archivos y Firefox se quejan como root. **Dentro de PRoot los permisos son simulados, así que es por compatibilidad, no por seguridad.** La app pasa al arranque la zona horaria, el formato 12/24 h y el idioma del teléfono; la fecha usa el *locale* del país de la zona horaria (en `es_US` falta «a. m./p. m.» y GNOME mostraba 24 h).

### Estructura del proyecto

```
app/src/main/java/com/coddily/ubuntu/
  MainActivity.kt    Interfaz (Compose): selector de sistema, iniciar, detener, empezar de cero
  Desktop.kt         Estado, servicio en primer plano y secuencia de instalación/arranque
  Rootfs.kt          Sistemas (Ubuntu, Kali): descarga verificada, extracción, borrado seguro
  Proot.kt           Lanzador de PRoot, montajes y /proc simulados, virgl
  Rapido.kt          Modo rápido: lanza la sesión con el traductor y prepara el servidor de sudo
  Audio.kt           Sonido: lee la tubería de PulseAudio y la reproduce con AudioTrack
  Gpu.kt             Detección de la GPU Adreno (si no hay, la sesión se dibuja con la CPU)
  LimiteProcesos.kt  Detección del límite de procesos de Android 12+ (para avisar al usuario)
  X11.kt             Arranque del servidor X integrado y valores de la pantalla
  XServerMain.java   Punto de entrada del servidor X (app_process)
  WaylandActivity.kt Pantalla de GNOME en Wayland (muestra los búferes con libvista.so) y entrada
  Teclado.kt         Teclado en pantalla compacto del modo Wayland
app/src/main/assets/
  start.sh           Arranque de la sesión (se ejecuta dentro del sistema)
  sesion-rapida.sh   Sesión del modo rápido (a través del traductor)
  sesion-wayland.sh  Sesión de GNOME en Wayland      wayland-setup.sh  PipeWire
  wine-setup.sh      Instala o quita Wine y DXVK      wine-lanzador.sh  Orden wine: prepara ~/.wine la primera vez
  puente             Puente entre mutter y la app (fuente en build-support/wayland)
  setup*.sh          Instalación de XFCE, GNOME y Kali
  gpu-setup.sh       Mesa para Adreno      extras.sh   sudo, Firefox y español
  audio-setup.sh     PulseAudio (sonido)
  gpu-select.so      Selección de driver por proceso (fuente en build-support/rootfs)
app/src/main/jniLibs/arm64-v8a/   PRoot, talloc, virgl… (de los paquetes de Termux), libtraductor.so y libvista.so
third_party/termux-x11            Servidor X y pantalla (submódulo)
third_party/patches/termux-x11    Nuestro parche a termux-x11
build-support/traductor/          El traductor del modo rápido (traductor.c) y su lanzador de pruebas
build-support/bench/              Benchmarks y experimentos del modo rápido
build-support/wayland/            Modo Wayland: parche de mutter, puente.c, vista.c (libvista.so) y compila-mutter.sh
build-support/                    gpu-select.c y ayudas para compilar en Windows
docs/sin-proot.md                 Cómo y por qué funciona el modo rápido, con mediciones
docs/wayland.md                   GNOME en Wayland: arquitectura y mediciones
```

## Compilar

```bash
git clone --recursive https://github.com/CarlosRTRT/linux-movil
cd linux-movil
./gradlew assembleDebug
```

Necesitas **JDK 21**, el **SDK de Android** (plataformas 34 y 36) con **NDK `29.0.14206865`** y CMake, **Python 3** y **bison** (los pide la compilación del servidor X). El *wrapper* descarga Gradle 8.13. El parche de `third_party/patches` se aplica solo al submódulo.

**Release firmado:** la clave vive fuera del repositorio y se pasa por variables de entorno; sin ellas el release sale sin firmar.

```bash
KEYSTORE_PATH=/ruta/clave.jks KEYSTORE_ALIAS=alias KEYSTORE_PASSWORD=… ./gradlew assembleRelease
```

**En Windows** (así se compila el proyecto):

- Que ninguna carpeta de la ruta del proyecto empiece por «u» (por ejemplo `E:\Desarrollo\ubuntu-movil`): `aidl` lee `\u…` como un escape Unicode y falla. Por eso este repositorio se compila desde `movil-ubuntu`.
- Python y bison (por ejemplo [win_flex_bison](https://github.com/lexxmark/winflexbison)) deben estar en el `PATH`.
- El CMake de termux-x11 llama a `/usr/bin/gcc`: hace falta un `gcc` de ese camino (en Windows, un script que reenvíe a `clang` del NDK).
- NTFS no distingue mayúsculas y `<xlocale.h>` choca con `X11/Xlocale.h`: [`build-support/windows/bionic-xlocale.h`](build-support/windows/bionic-xlocale.h) lo resuelve y el `build.gradle.kts` raíz lo incluye solo en Windows.

### Depurar

Las compilaciones **debug** (nunca las release) traen un gancho para probar desde el PC:

```bash
adb shell am start --activity-single-top -n com.coddily.ubuntu/.MainActivity --es flavor Kali --es do start
adb shell am start --activity-single-top -n com.coddily.ubuntu/.MainActivity --es sh "uname -a"   # dentro del sistema
adb shell run-as com.coddily.ubuntu cat files/setup.log                                            # registro con hora
```

`flavor` acepta `Xfce`, `Gnome` y `Kali`. `--ez rapido true` (o `false`) activa o desactiva el modo rápido sin tocar la pantalla, `--ez wayland true` (o `false`) GNOME en Wayland, `--ez wine true` (o `false`) los programas de Windows, y `--ez abrir true` abre la pantalla del escritorio en marcha. Con `/root/.x11-debug` dentro del sistema se activa el registro del servidor X, y `/root/.session-env` (`/root/.sesion-env` en modo rápido) se ejecuta al arrancar la sesión (útil para probar variables de entorno sin recompilar). `/root/.x11-env` agrega variables al servidor X (una por línea, `NOMBRE=valor`).

Si algo se congela: `/proc/<pid>/task/*/syscall` muestra en qué llamada está bloqueado cada hilo, y [`build-support/depuracion/pila.c`](build-support/depuracion/pila.c), cargada con `LD_PRELOAD`, hace que con `kill -USR2 <pid>` cada hilo escriba su pila en `/tmp/pila-<pid>.txt` (gdb no sirve en teléfonos cuyo kernel no deja leer la memoria de otro proceso).

## Limitaciones conocidas

- **La aceleración es solo para GPU Adreno.** En otras GPU se usa la CPU (más lento); probado en un teléfono MediaTek con GPU Mali.
- Firefox funciona **sin su sandbox de pestañas** (limitación de PRoot).
- PRoot interpone cada llamada al sistema: el trabajo con muchos archivos es más lento que en un Linux nativo. El modo rápido lo evita, pero es experimental.
- Chromium no se puede instalar: en Ubuntu es un *snap*, que no funciona sin systemd (VS Code y las demás apps Electron sí funcionan, con GPU).
- No hay `systemd` ni `snap`.
- **GNOME en Wayland** es experimental: el teclado de Android (Gboard) no escribe ahí; se usa el teclado propio.
- En Kali, Firefox sale en inglés; en Ubuntu XFCE, la Terminal y el gestor de archivos tienen los menús en inglés.
- Probada en Android 17 y 14. En Android 12 y 13 el límite de procesos solo se quita con `adb`.

## Colaborar

**Todo aporte es bienvenido**: bugs, ideas de mejora y, sobre todo, **pruebas en otros teléfonos y GPU**. Abre un [issue](https://github.com/CarlosRTRT/linux-movil/issues) o un *pull request*. Si reportas un fallo, pega el reporte de la app: al final de la pantalla principal pulsa **«Copiar registro»** (copia el modelo del teléfono, la versión de Android, el procesador, la GPU detectada, en qué está cada hilo del escritorio y del servidor X —sirve para diagnosticar congelamientos— y el final del registro, sin datos personales) y pégalo en el issue. Con `adb`, el registro completo está en `files/setup.log`.

Siguientes pasos: probar en más dispositivos y otras Adreno, micrófono, la pantalla externa (estilo DeX), y aceleración para GPU Mali (driver panfrost de Mesa).

## Licencia y créditos

Software libre bajo la **GNU GPL v3 o posterior** (ver [LICENSE](LICENSE) y [NOTICE.md](NOTICE.md)), © 2026 Coddily. Quien redistribuya una versión modificada debe hacerlo bajo la misma licencia y publicar su código fuente.

Construido sobre el trabajo de la comunidad del software libre: [PRoot](https://github.com/termux/proot) y los paquetes de [Termux](https://github.com/termux), [termux-x11](https://github.com/termux/termux-x11), [Mesa](https://www.mesa3d.org/) y el trabajo de [lfdevs](https://github.com/lfdevs/mesa-for-android-container) para Adreno en contenedores, [udroid-app](https://github.com/RandomCoderOrg/udroid-app) y [proot-distro](https://github.com/termux/proot-distro).

Ubuntu es una marca registrada de Canonical Ltd. y Kali Linux es una marca de OffSec Services Limited. Este proyecto no está afiliado ni respaldado por ninguna de las dos.
