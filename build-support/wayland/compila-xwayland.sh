#!/bin/bash
# Compila en el teléfono (Ubuntu, modo rápido) el Xwayland de Ubuntu con xwayland-gbm-kgsl.patch y lo deja en
# /opt/xwayland-propio. La sesión Wayland (app/src/main/assets/sesion-wayland.sh) lo pone en /usr/bin/Xwayland solo si
# VERSION coincide con el paquete xwayland instalado, y le da XWAYLAND_GBM_DEVICE=/dev/kgsl-3d0: glamor y DRI3 con la Adreno.
# Requisitos: deb-src, `sudo apt-get build-dep xwayland`, `apt-get source xwayland` en /root/src.
# Uso: bash compila-xwayland.sh /ruta/a/xwayland-gbm-kgsl.patch
set -e
PARCHE=$(realpath "$1")
cd /root/src/xwayland-23.2.6
patch -p1 -N --dry-run < "$PARCHE" >/dev/null 2>&1 && patch -p1 -N < "$PARCHE"
# Las mismas opciones que el paquete de Ubuntu (debian/rules); compila en obj-aarch64-linux-gnu
[ -d obj-aarch64-linux-gnu ] || debian/rules override_dh_auto_configure
ninja -C obj-aarch64-linux-gnu -j8
rm -rf /opt/xwayland-propio; mkdir -p /opt/xwayland-propio
cp obj-aarch64-linux-gnu/hw/xwayland/Xwayland /opt/xwayland-propio/
dpkg-parsechangelog -S Version > /opt/xwayland-propio/VERSION
ls -la /opt/xwayland-propio
# Para publicarlo (la sesión lo descarga del release «xwayland-propio» según la versión de xwayland):
#   cd /tmp && rm -rf pkg && mkdir -p pkg && cp -a /opt/xwayland-propio pkg/ && strip --strip-unneeded pkg/xwayland-propio/Xwayland &&
#   F=xwayland-propio_$(tr '~+:' '...' < /opt/xwayland-propio/VERSION)_arm64.tar.gz && tar --owner=0 --group=0 -czf $F -C pkg xwayland-propio &&
#   sha256sum $F > $F.sha256        # y subir los dos: gh release upload xwayland-propio $F $F.sha256
