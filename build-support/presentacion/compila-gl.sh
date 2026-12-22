#!/bin/bash
# Compila nuestro OpenGL de la Adreno (freedreno sobre KGSL, con GLX, EGL y GLES) dentro de Ubuntu, en el teléfono, a
# partir del Mesa de lfdevs, y lo empaqueta en /root/gl-propio_arm64.tar.gz (lo que descarga gl-setup.sh).
# Lleva nuestro parche (mesa-gl-servidor.patch): con MESA_DRI3_SERVER_PIXMAPS=1 dibuja en búferes que reserva el
# servidor X (AHardwareBuffer en termux-x11), que Android muestra sin copiarlos y el servidor copia con la GPU.
# También deja importar en KGSL un AHardwareBuffer comprimido (UBWC), que es donde dibuja mutter en la sesión Wayland
# (build-support/wayland/mutter-salida-app.patch).
# Es un "vendor" aparte de glvnd (propio): libGLX_propio, libEGL_propio y libgallium-<versión>-propio conviven con el
# Mesa del sistema sin pisarlo, y cada programa elige uno con __GLX_VENDOR_LIBRARY_NAME=propio y
# __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/ubuntu-movil/50_propio.json (lo hace gpu-select.so).
# Requisitos: los de compila-turnip.sh (Meson >= 1.4 en /opt/meson, código en /root/mesa) y libglvnd-dev. Tarda ~15 min.
set -e
cd /root/mesa
P=/root/mesa-gl-servidor.patch # copiado del repo
[ ! -f $P ] || git apply --reverse --check $P 2>/dev/null || git apply $P
[ -d build-propio ] || /opt/meson/bin/meson setup build-propio \
  --prefix=/usr --libdir=lib/aarch64-linux-gnu --buildtype=release -Db_ndebug=true \
  -Dgallium-drivers=freedreno -Dfreedreno-kmds=kgsl,msm -Dvulkan-drivers= -Dplatforms=x11 \
  -Dglx=dri -Dglvnd=enabled -Dglvnd-vendor-name=propio -Degl=enabled -Dgbm=disabled -Dgles1=disabled -Dgles2=enabled \
  -Dgallium-va=disabled -Dgallium-rusticl=false -Dgallium-extra-hud=false \
  -Dllvm=disabled -Dvalgrind=disabled -Dlibunwind=disabled -Dbuild-tests=false -Dtools=[] -Dvulkan-layers=[]
time ninja -C build-propio -j8
rm -rf /root/gl-dest
DESTDIR=/root/gl-dest ninja -C build-propio install >/dev/null
# Solo lo que tiene nombre propio. El JSON de EGL no va a egl_vendor.d: ahí glvnd lo cargaría en todos los programas.
cd /root/gl-dest
L=usr/lib/aarch64-linux-gnu
mkdir -p usr/share/ubuntu-movil
mv usr/share/glvnd/egl_vendor.d/50_propio.json usr/share/ubuntu-movil/
tar -czf /root/gl-propio_arm64.tar.gz $L/libgallium-*-propio.so $L/libGLX_propio.so.0 $L/libGLX_propio.so.0.0.0 \
  $L/libEGL_propio.so.0 $L/libEGL_propio.so.0.0.0 usr/share/ubuntu-movil/50_propio.json
tar -tvzf /root/gl-propio_arm64.tar.gz
sha256sum /root/gl-propio_arm64.tar.gz
echo COMPILA-GL-OK
