set -e
# Nuestro OpenGL de la Adreno (Mesa freedreno con GLX, EGL y GLES, con nuestro parche: dibuja en búferes del servidor
# X, que Android muestra sin copiarlos y el servidor copia con la GPU). Es un vendor aparte de glvnd (propio): no pisa
# el Mesa del sistema, y gpu-select.so lo elige para cada programa. Cómo se compila: build-support/presentacion/compila-gl.sh
URL=https://github.com/CarlosRTRT/linux-movil/releases/download/gl-propio-r2/gl-propio-r2_arm64.tar.gz
SHA=d0d27402de3c91d8de038ec75f2c76594e9b4de7e2fef46047dd689d46d4db92
echo '>> Descargando el OpenGL de la GPU'
curl -fL --retry 3 -o /tmp/gl.tgz "$URL"
echo "$SHA  /tmp/gl.tgz" | sha256sum -c -
rm -rf /opt/mesa-propio-gl # r1, solo para gnome-shell
tar --no-same-owner -xzf /tmp/gl.tgz -C /
rm /tmp/gl.tgz
ldconfig
touch /root/.gl-propio-2-done
