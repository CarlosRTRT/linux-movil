#!/bin/bash
# Compila nuestro OpenGL de la Adreno (freedreno sobre KGSL: libgallium + libGLX_mesa) dentro de Ubuntu, en el
# teléfono, a partir del Mesa de lfdevs, y lo empaqueta en /root/gl-propio_arm64.tar.gz (lo que descarga gl-setup.sh).
# Lleva nuestro parche: con MESA_DRI3_SERVER_PIXMAPS=1 dibuja en búferes que reserva el servidor X (AHardwareBuffer
# en termux-x11), que Android muestra sin copiarlos. Solo lo usa gnome-shell (gpu-select.so); el Mesa del sistema no
# se toca. Se instala en /opt/mesa-propio-gl. Para usarlo en un programa:
#   LD_LIBRARY_PATH=/opt/mesa-propio-gl/lib/aarch64-linux-gnu MESA_DRI3_SERVER_PIXMAPS=1 programa
# Requisitos: los de compila-turnip.sh (Meson >= 1.4 en /opt/meson, código en /root/mesa) y libglvnd-dev. Tarda ~13 min.
set -e
cd /root/mesa
P=/root/mesa-gl-servidor.patch # copiado del repo
[ ! -f $P ] || git apply --reverse --check $P 2>/dev/null || git apply $P
[ -d build-gl ] || /opt/meson/bin/meson setup build-gl \
  --prefix=/opt/mesa-propio-gl --libdir=lib/aarch64-linux-gnu --buildtype=release -Db_ndebug=true \
  -Dgallium-drivers=freedreno -Dfreedreno-kmds=kgsl,msm -Dvulkan-drivers= -Dplatforms=x11 \
  -Dglx=dri -Dglvnd=enabled -Degl=disabled -Dgbm=disabled -Dgles1=disabled -Dgles2=disabled \
  -Dgallium-va=disabled -Dgallium-rusticl=false -Dgallium-extra-hud=false \
  -Dllvm=disabled -Dvalgrind=disabled -Dlibunwind=disabled -Dbuild-tests=false -Dtools=[] -Dvulkan-layers=[]
time ninja -C build-gl -j8
ninja -C build-gl install >/dev/null
# Solo lo que carga gnome-shell (lo demás que instala Meson no lo usa nadie)
L=opt/mesa-propio-gl/lib/aarch64-linux-gnu
tar -C / -czf /root/gl-propio_arm64.tar.gz $L/libgallium-27.0.0-devel.so $L/libGLX_mesa.so.0 $L/libGLX_mesa.so.0.0.0
ls -la /root/gl-propio_arm64.tar.gz
sha256sum /root/gl-propio_arm64.tar.gz
echo COMPILA-GL-OK
