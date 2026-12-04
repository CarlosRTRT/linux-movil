# Ubuntu Móvil: sesión del modo rápido (sin PRoot, con el traductor). La lanza la app después de que start.sh, con
# PRoot, haya preparado el sistema y guardado las variables de la sesión en /tmp/sesion-rapida.env.
. /tmp/sesion-rapida.env
export HOME=/home/usuario USER=usuario LOGNAME=usuario
mkdir -p "$XDG_RUNTIME_DIR"; chmod 700 "$XDG_RUNTIME_DIR"
cd "$HOME"
if [ "$SESION" = gnome ]; then
  # Bus del sistema (lo necesita GNOME); configuración preparada por start.sh
  mkdir -p /run/dbus; rm -f /run/dbus/pid /run/dbus/system_bus_socket
  dbus-daemon --config-file=/etc/dbus-1/proot-system.conf --fork
  dbus-launch --exit-with-session gnome-session --session=ubuntu > /tmp/session.log 2>&1 &
  # GNOME tarda: no decir "listo" hasta que la interfaz exista
  for i in $(seq 180); do grep -q "GNOME Shell started" /tmp/session.log && break; sleep 1; done
else
  dbus-launch --exit-with-session startxfce4 > /tmp/session.log 2>&1 &
fi
echo ">> sesión lanzada (modo rápido, sin PRoot)"
echo READY
wait
