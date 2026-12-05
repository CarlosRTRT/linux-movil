# Prueba de parpadeo: bash ~/prueba-parpadeo.sh [immediate|mailbox] [propio]
# "propio": con nuestro Turnip (espera a la GPU antes de presentar). Orden: 1) Vulkan a pantalla completa
# 2) OpenGL a pantalla completa  3) Vulkan en ventana. 10 s cada una.
export TU_DEBUG=noubwc FD_MESA_DEBUG=noubwc MESA_VK_WSI_PRESENT_MODE=${1:-immediate} vblank_mode=0
[ "$2" = propio ] && export VK_DRIVER_FILES=/opt/mesa-propio/share/vulkan/icd.d/freedreno_icd.aarch64.json
r() { glmark2 "$@" -b build:duration=10 2>&1 | grep -o "FPS: [0-9]*"; }
echo "== $1 $2 1 Vulkan pantalla completa: $(MESA_LOADER_DRIVER_OVERRIDE=zink r --fullscreen)"
echo "== $1 $2 2 OpenGL pantalla completa: $(MESA_LOADER_DRIVER_OVERRIDE=kgsl r --fullscreen)"
echo "== $1 $2 3 Vulkan en ventana: $(MESA_LOADER_DRIVER_OVERRIDE=zink r)"
echo FIN
