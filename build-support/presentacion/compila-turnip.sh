#!/bin/bash
# Compila nuestro Turnip (driver Vulkan de la Adreno) dentro de Ubuntu, en el teléfono, a partir del Mesa de lfdevs.
# Solo Turnip: ahí está el WSI de X11 (cómo se presentan los cuadros), y Zink/GNOME lo usa por debajo. El resto del
# Mesa del sistema (freedreno GL, Zink) no se toca. Se instala en /opt/mesa-propio; para usarlo en un programa:
#   VK_DRIVER_FILES=/opt/mesa-propio/share/vulkan/icd.d/freedreno_icd.aarch64.json programa
# Requisitos: ver prep en docs/presentacion-sin-copias.md (Meson >= 1.4 en /opt/meson, código en /root/mesa).
#
# freedreno-kmds lleva también msm aunque el teléfono solo tiene KGSL: con Turnip solo y kgsl, Meson decide que no hay
# DRM, deja la plataforma DRI en "none" y el WSI de X11 pierde DRI3 (Zink a pantalla completa: 22 FPS en vez de 273).
# lfdevs no lo nota porque compila también los drivers de OpenGL. En el teléfono Turnip no encuentra /dev/dri y usa KGSL.
set -e
cd /root/mesa
# Nuestro parche, copiado del repo a /root (se aplica si aún no lo está): esperar a la GPU antes de presentar (KGSL no
# tiene sincronización implícita: parpadeo y líneas) y cuadros sin copias (MESA_VK_WSI_SERVER_PIXMAPS=1, experimental)
P=/root/mesa-ubuntu-movil.patch
[ ! -f $P ] || git apply --reverse --check $P 2>/dev/null || git apply $P
[ -d build ] || /opt/meson/bin/meson setup build \
  --prefix=/opt/mesa-propio --buildtype=release -Db_ndebug=true \
  -Dvulkan-drivers=freedreno -Dfreedreno-kmds=kgsl,msm -Dgallium-drivers= -Dplatforms=x11 \
  -Dopengl=false -Dglx=disabled -Degl=disabled -Dgbm=disabled -Dgles1=disabled -Dgles2=disabled \
  -Dllvm=disabled -Dvalgrind=disabled -Dlibunwind=disabled -Dbuild-tests=false -Dtools=[] -Dvulkan-layers=[]
time ninja -C build -j8
ninja -C build install >/dev/null
ls -la /opt/mesa-propio/lib/*/libvulkan_freedreno.so /opt/mesa-propio/share/vulkan/icd.d/
echo COMPILA-OK
