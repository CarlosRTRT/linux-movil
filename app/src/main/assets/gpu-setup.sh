set -e
export DEBIAN_FRONTEND=noninteractive
# Mesa con soporte Adreno (KGSL) para contenedores Android: https://github.com/lfdevs/mesa-for-android-container
URL=https://github.com/lfdevs/mesa-for-android-container/releases/download/mesa-27.0.0-devel-20261025-r2/mesa-for-android-container_27.0.0-devel-20261025-r2_ubuntu_noble_arm64.tar.gz
SHA=6c456733fe9d3ef7a7a2d6c5519a42d55023f634842c16b48a8b9a817927f846
MESA="libgl1 libegl1 libgl1-mesa-dri libglx-mesa0 libegl-mesa0 libgbm1 mesa-libgallium mesa-vulkan-drivers"
HOLD="libegl-mesa0 libgbm1 libgl1-mesa-dri libglx-mesa0 mesa-libgallium mesa-vulkan-drivers"
echo '>> Preparando los drivers de la GPU'
apt-mark unhold $HOLD >/dev/null 2>&1 || true # por si se reinstala: apt no toca paquetes retenidos
apt-get install -y --no-install-recommends curl ca-certificates $MESA
curl -fL --retry 3 -o /tmp/mesa.tgz "$URL"
echo "$SHA  /tmp/mesa.tgz" | sha256sum -c -
tar -xzf /tmp/mesa.tgz -C /
rm /tmp/mesa.tgz
ldconfig
# Que una actualización de Ubuntu no pise este Mesa con el suyo (que no sabe usar la Adreno)
apt-mark hold $HOLD >/dev/null
touch /root/.gpu-done
echo '>> GPU lista'
