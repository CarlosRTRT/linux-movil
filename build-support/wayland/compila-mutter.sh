#!/bin/bash
# Compila en el teléfono (Ubuntu, modo rápido) el mutter de Ubuntu con nuestros parches (mutter-buferes-app.patch,
# mutter-reloj-app.patch, mutter-entrada-app.patch, mutter-salida-app.patch) y deja sus librerías en /opt/mutter-propio/lib. Solo la sesión Wayland
# (app/src/main/assets/sesion-wayland.sh) las carga, con LD_LIBRARY_PATH, y solo si VERSION coincide con el
# libmutter-14-0 instalado más la revisión de los parches.
# Requisitos: deb-src en /etc/apt/sources.list.d/ubuntu.sources, `sudo apt-get build-dep mutter`,
# `apt-get source mutter` en /root/src. Uso: bash compila-mutter.sh /ruta/a/mutter-*.patch
# Al cambiar un parche, subir REVISION aquí y en sesion-wayland.sh.
set -e
REVISION=4
cd /root/src/mutter-46.2
for PARCHE in "$@"; do
  PARCHE=$(realpath "$PARCHE")
  patch -p1 -N --dry-run < "$PARCHE" >/dev/null 2>&1 && patch -p1 -N < "$PARCHE"
done
[ -d build-propio ] && meson configure build-propio -Dprofiler=true
[ -d build-propio ] || meson setup build-propio --prefix=/usr --libdir=lib/aarch64-linux-gnu --buildtype=plain \
    -Dauto_features=enabled -Degl_device=true -Dremote_desktop=true -Dwayland_eglstream=true \
    -Dlibdisplay_info=disabled -Dtests=false -Dcore_tests=false -Dinstalled_tests=false
ninja -C build-propio -j8
# Solo libmutter: cogl y clutter son las del sistema (GObject Introspection las carga por ruta; dos copias traban)
rm -rf /opt/mutter-propio/lib; mkdir -p /opt/mutter-propio/lib
cp -a build-propio/src/libmutter-14.so* /opt/mutter-propio/lib/
echo "$(dpkg-parsechangelog -S Version)+$REVISION" > /opt/mutter-propio/VERSION
ls -la /opt/mutter-propio/lib
# Para publicarlo (la sesión lo descarga del release «mutter-propio» según la versión de libmutter-14-0, sesion-wayland.sh):
#   cd /tmp && rm -rf pkg && mkdir -p pkg/mutter-propio/lib && cp -a /opt/mutter-propio/lib/libmutter-14.so* pkg/mutter-propio/lib/ &&
#   rm -rf pkg/mutter-propio/lib/*.p && cp /opt/mutter-propio/VERSION pkg/mutter-propio/ && strip --strip-unneeded pkg/mutter-propio/lib/*.so.0.0.0 &&
#   F=mutter-propio_$(tr '~+:' '...' < /opt/mutter-propio/VERSION)_arm64.tar.gz && tar --owner=0 --group=0 -czf $F -C pkg mutter-propio &&
#   sha256sum $F > $F.sha256        # y subir los dos: gh release upload mutter-propio $F $F.sha256
