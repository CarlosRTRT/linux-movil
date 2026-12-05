set -e
# Nuestro Turnip (driver Vulkan de la Adreno con nuestro parche: espera a la GPU antes de presentar) en /opt/mesa-propio, aparte del Mesa
# del sistema; start.sh lo elige con VK_DRIVER_FILES si está. Cómo se compila: docs/presentacion-sin-copias.md
URL=https://github.com/CarlosRTRT/linux-movil/releases/download/turnip-propio-r2/turnip-propio-r2_arm64.tar.gz
SHA=def581641887a1bbea118f0d753ce5360ccc096a1d0d6bff807b7c1582a0c8be
echo '>> Descargando el driver de la GPU'
curl -fL --retry 3 -o /tmp/turnip.tgz "$URL"
echo "$SHA  /tmp/turnip.tgz" | sha256sum -c -
tar --no-same-owner -xzf /tmp/turnip.tgz -C /
rm /tmp/turnip.tgz
touch /root/.turnip-2-done
