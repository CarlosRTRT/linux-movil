set -e
export DEBIAN_FRONTEND=noninteractive
# Mesa con soporte Adreno (KGSL) para contenedores Android: https://github.com/lfdevs/mesa-for-android-container
# Una compilación por sistema: Ubuntu 24.04 (noble) o Debian testing (base de Kali rolling)
R=https://github.com/lfdevs/mesa-for-android-container/releases/download/mesa-27.0.0-devel-20261025-r2
. /etc/os-release
case "$ID" in
  ubuntu) URL=$R/mesa-for-android-container_27.0.0-devel-20261025-r2_ubuntu_noble_arm64.tar.gz
          SHA=6c456733fe9d3ef7a7a2d6c5519a42d55023f634842c16b48a8b9a817927f846 ;;
  kali)   URL=$R/mesa-for-android-container_27.0.0-devel-20261025-r2_debian_testing_arm64.tar.gz
          SHA=25a05d624bb215b656b8446d1b559e36af24e8f7d9c1529445fe97f6f777dc73 ;;
  *) echo "ERROR: sin Mesa para $ID"; exit 1 ;;
esac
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
# Que una actualización del sistema no pise este Mesa con el suyo (que no sabe usar la Adreno)
apt-mark hold $HOLD >/dev/null
touch /root/.gpu-done
echo '>> GPU lista'
