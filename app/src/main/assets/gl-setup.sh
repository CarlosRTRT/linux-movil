set -e
# Nuestro OpenGL de la Adreno (Mesa freedreno con nuestro parche: dibuja en búferes del servidor X, que Android muestra
# sin copiarlos) en /opt/mesa-propio-gl, aparte del Mesa del sistema. Solo lo usa gnome-shell (gpu-select.so).
# Cómo se compila: build-support/presentacion/compila-gl.sh
URL=https://github.com/CarlosRTRT/linux-movil/releases/download/gl-propio-r1/gl-propio-r1_arm64.tar.gz
SHA=1e880409c8663e081052d3a80bfb5859f21f2554449fd3370ade8536dabc7ddb
echo '>> Descargando el OpenGL de la GPU'
curl -fL --retry 3 -o /tmp/gl.tgz "$URL"
echo "$SHA  /tmp/gl.tgz" | sha256sum -c -
tar --no-same-owner -xzf /tmp/gl.tgz -C /
rm /tmp/gl.tgz
touch /root/.gl-propio-1-done
