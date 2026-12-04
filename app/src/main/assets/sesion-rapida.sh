# Ubuntu Móvil: sesión XFCE del modo rápido (sin PRoot). La lanza la app después de que start.sh, con PRoot,
# haya preparado el sistema y guardado las variables de la sesión en /tmp/sesion-rapida.env.
. /tmp/sesion-rapida.env
export HOME=/home/usuario USER=usuario LOGNAME=usuario
mkdir -p "$XDG_RUNTIME_DIR"; chmod 700 "$XDG_RUNTIME_DIR"
cd "$HOME"
dbus-launch --exit-with-session startxfce4 > /tmp/session.log 2>&1 &
echo ">> sesión lanzada (modo rápido, sin PRoot)"
echo READY
wait
