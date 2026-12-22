set -e
# Nuestro OpenGL de la Adreno (Mesa freedreno con GLX, EGL y GLES, con nuestro parche: dibuja en búferes del servidor
# X, que Android muestra sin copiarlos y el servidor copia con la GPU; r3: mutter en Wayland dibuja en búferes
# comprimidos de la app). Es un vendor aparte de glvnd (propio): no pisa
# el Mesa del sistema, y gpu-select.so lo elige para cada programa. Cómo se compila: build-support/presentacion/compila-gl.sh
URL=https://github.com/CarlosRTRT/linux-movil/releases/download/gl-propio-r3/gl-propio-r3_arm64.tar.gz
SHA=4e23362e93eb0424da796f603c3a42f948c48a1a909d218f531c733aea79eb08
echo '>> Descargando el OpenGL de la GPU'
curl -fL --retry 3 -o /tmp/gl.tgz "$URL"
echo "$SHA  /tmp/gl.tgz" | sha256sum -c -
rm -rf /opt/mesa-propio-gl # r1, solo para gnome-shell
tar --no-same-owner -xzf /tmp/gl.tgz -C /
rm /tmp/gl.tgz
ldconfig
touch /root/.gl-propio-3-done
