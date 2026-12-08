#!/bin/bash
# Compila en el teléfono (Ubuntu, modo rápido) el mutter de Ubuntu con mutter-buferes-app.patch y deja sus
# librerías en /opt/mutter-propio/lib. Solo la sesión Wayland (app/src/main/assets/sesion-wayland.sh) las carga, con LD_LIBRARY_PATH, y solo si
# VERSION coincide con el libmutter-14-0 instalado.
# Requisitos: deb-src en /etc/apt/sources.list.d/ubuntu.sources, `sudo apt-get build-dep mutter`,
# `apt-get source mutter` en /root/src. Uso: bash compila-mutter.sh /ruta/a/mutter-buferes-app.patch
set -e
PARCHE=$(realpath "$1")
cd /root/src/mutter-46.2
patch -p1 -N --dry-run < "$PARCHE" >/dev/null 2>&1 && patch -p1 -N < "$PARCHE"
[ -d build-propio ] && meson configure build-propio -Dprofiler=true
[ -d build-propio ] || meson setup build-propio --prefix=/usr --libdir=lib/aarch64-linux-gnu --buildtype=plain \
    -Dauto_features=enabled -Degl_device=true -Dremote_desktop=true -Dwayland_eglstream=true \
    -Dlibdisplay_info=disabled -Dtests=false -Dcore_tests=false -Dinstalled_tests=false
ninja -C build-propio -j8
# Solo libmutter: cogl y clutter son las del sistema (GObject Introspection las carga por ruta; dos copias traban)
rm -rf /opt/mutter-propio/lib; mkdir -p /opt/mutter-propio/lib
cp -a build-propio/src/libmutter-14.so* /opt/mutter-propio/lib/
dpkg-parsechangelog -S Version > /opt/mutter-propio/VERSION
ls -la /opt/mutter-propio/lib
