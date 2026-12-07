# Ubuntu Móvil — avisos de licencia

Copyright (C) 2026 Coddily

Este programa es software libre: puedes redistribuirlo y/o modificarlo bajo los términos de la
**GNU General Public License** publicada por la Free Software Foundation, versión 3 de la licencia
o (a tu elección) cualquier versión posterior. Se distribuye SIN NINGUNA GARANTÍA. Consulta el
archivo [LICENSE](LICENSE).

Quien redistribuya este programa o una versión modificada debe hacerlo bajo la misma licencia,
publicar el código fuente correspondiente y conservar este aviso de copyright.

## Software de terceros incluido

| Componente | Uso | Licencia | Origen |
|---|---|---|---|
| termux-x11 (`third_party/termux-x11`) | Servidor X y pantalla integrados | GPL-3.0 | https://github.com/termux/termux-x11 |
| X.Org xserver, pixman, libX11 y bibliotecas X (vía termux-x11) | Servidor X | MIT / X11 | https://gitlab.freedesktop.org/xorg |
| PRoot (`libproot.so`, `libproot-loader.so`) | Contenedor de Ubuntu | GPL-2.0-or-later | https://github.com/termux/proot |
| talloc (`libtalloc.so`) | Dependencia de PRoot | LGPL-3.0-or-later | https://talloc.samba.org |
| libandroid-shmem | Dependencia de PRoot | BSD-3-Clause | https://github.com/termux/libandroid-shmem |
| virglrenderer (`libvirgl_server.so`, `libvirglrenderer.so`) | GPU vía virgl (modo compatible) | MIT | https://gitlab.freedesktop.org/virgl/virglrenderer |
| libepoxy, gl4es (dentro de `libepoxy.so`) | GPU vía virgl | MIT | https://github.com/anholt/libepoxy, https://github.com/ptitSeb/gl4es |

Los binarios de PRoot, talloc, libandroid-shmem y virglrenderer provienen de los paquetes de
[Termux](https://packages.termux.dev) y se ejecutan como programas independientes.

## Cambios propios sobre software de terceros

- `third_party/patches/termux-x11/0001-dri3-exportar-pixmaps.patch`: modificación de termux-x11 (GPL-3.0) que
  implementa `fds_from_pixmap` de DRI3 con memoria de `/dev/dma_heap`. Parte de la idea del parche 0015 de
  [udroid-app](https://github.com/RandomCoderOrg/udroid-app) (MIT), reescrito a medida.
- `build-support/rootfs/gpu-select.c` (`gpu-select.so`): código propio, GPL-3.0-or-later.
- `build-support/traductor/traductor.c` (`libtraductor.so`, el modo rápido): código propio, GPL-3.0-or-later. No
  incluye código de terceros. Detalles en [docs/sin-proot.md](docs/sin-proot.md).

## Descargado al instalar (no incluido en el APK)

- Ubuntu Base 24.04 y sus paquetes, de los servidores de Canonical (licencias de cada paquete).
- Kali Linux (sistema base de NetHunter para ARM64) y sus paquetes, de los servidores de Kali (licencias de cada paquete).
- Mesa para contenedores Android con soporte Adreno, de
  [lfdevs/mesa-for-android-container](https://github.com/lfdevs/mesa-for-android-container) (MIT), una compilación
  para Ubuntu 24.04 y otra para Debian testing.
- Nuestras compilaciones de Mesa (MIT) a partir de ese código, con nuestros parches (en `build-support/presentacion`):
  Turnip (Vulkan) y freedreno (OpenGL, solo para gnome-shell), de las releases `turnip-propio-r2` y `gl-propio-r1`
  de este repositorio.
- Firefox, del repositorio APT oficial de Mozilla (MPL-2.0).
- PulseAudio (sonido), de los repositorios de cada sistema (LGPL-2.1-or-later).

Ubuntu es una marca registrada de Canonical Ltd. y Kali Linux es una marca de OffSec Services Limited. Este proyecto
no está afiliado ni respaldado por ninguna de las dos.
