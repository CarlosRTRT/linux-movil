set -e
# Nuestro Turnip (driver Vulkan de la Adreno, con el parche de cuadros sin copias) en /opt/mesa-propio, aparte del Mesa
# del sistema: solo lo usa quien lo pida (VK_DRIVER_FILES). Cómo se compila: docs/presentacion-sin-copias.md
URL=https://github.com/CarlosRTRT/linux-movil/releases/download/turnip-propio-r1/turnip-propio-r1_arm64.tar.gz
SHA=53a6d91e2e80574c65c05c4fa99a149b5160d479dd5904cb4db4dcfafc2f1971
echo '>> Descargando el driver experimental de la GPU'
curl -fL --retry 3 -o /tmp/turnip.tgz "$URL"
echo "$SHA  /tmp/turnip.tgz" | sha256sum -c -
tar --no-same-owner -xzf /tmp/turnip.tgz -C /
rm /tmp/turnip.tgz
touch /root/.turnip-1-done
