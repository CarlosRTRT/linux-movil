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
| GNU C Library: cargador (`libglibc-ld.so`) y `libc.so.6` (`assets/rapido/`) | Modo rápido (sin PRoot) | LGPL-2.1-or-later | Paquete `libc6` 2.39-0ubuntu8.12 de Ubuntu (arm64); fuente: https://launchpad.net/ubuntu/+source/glibc/2.39-0ubuntu8.12 |

Los binarios de PRoot, talloc, libandroid-shmem y virglrenderer provienen de los paquetes de
[Termux](https://packages.termux.dev) y se ejecutan como programas independientes.

## Cambios propios sobre software de terceros

- `third_party/patches/termux-x11/0001-dri3-exportar-pixmaps.patch`: modificación de termux-x11 (GPL-3.0) que
  implementa `fds_from_pixmap` de DRI3 con memoria de `/dev/dma_heap`. Parte de la idea del parche 0015 de
  [udroid-app](https://github.com/RandomCoderOrg/udroid-app) (MIT), reescrito a medida.
- `build-support/rootfs/gpu-select.c` (`gpu-select.so`): código propio, GPL-3.0-or-later.
- glibc (LGPL-2.1-or-later): en las copias de `ld-linux-aarch64.so.1` y `libc.so.6` se sustituyen las instrucciones
  `svc #0` de `rseq`, `set_robust_list` y `get_robust_list` por `movn x0, #37` (devuelven `-ENOSYS`), porque el filtro
  seccomp de las apps de Android mata el proceso si se llaman. Lo hace `build-support/bench/parchear-glibc.ps1`; el
  resto de los binarios queda igual. Detalles en [docs/sin-proot.md](docs/sin-proot.md).
- `build-support/bench/fdat.c` (`assets/rapido/fdat.so`): código propio, GPL-3.0-or-later. Se carga junto a
  fakechroot (LGPL-2.1-or-later), que no se incluye en el APK.

## Descargado al instalar (no incluido en el APK)

- Ubuntu Base 24.04 y sus paquetes, de los servidores de Canonical (licencias de cada paquete).
- Kali Linux (sistema base de NetHunter para ARM64) y sus paquetes, de los servidores de Kali (licencias de cada paquete).
- Mesa para contenedores Android con soporte Adreno, de
  [lfdevs/mesa-for-android-container](https://github.com/lfdevs/mesa-for-android-container) (MIT), una compilación
  para Ubuntu 24.04 y otra para Debian testing.
- Firefox, del repositorio APT oficial de Mozilla (MPL-2.0).
- fakechroot (LGPL-2.1-or-later), de los repositorios de Ubuntu, solo si se activa el modo rápido.

Ubuntu es una marca registrada de Canonical Ltd. y Kali Linux es una marca de OffSec Services Limited. Este proyecto
no está afiliado ni respaldado por ninguna de las dos.
