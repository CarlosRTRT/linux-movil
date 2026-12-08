# Ubuntu Móvil: sesión del modo rápido (sin PRoot, con el traductor). La lanza la app después de que start.sh, con
# PRoot, haya preparado el sistema y guardado las variables de la sesión en /tmp/sesion-rapida.env.
. /tmp/sesion-rapida.env
# Pruebas: variables extra para toda la sesión (export NOMBRE=valor), sin recompilar
[ -f /root/.sesion-env ] && . /root/.sesion-env
export HOME=/home/usuario USER=usuario LOGNAME=usuario
mkdir -p "$XDG_RUNTIME_DIR"; chmod 700 "$XDG_RUNTIME_DIR"
cd "$HOME"
# Sonido (configuración escrita por start.sh): salida por la tubería que lee la app
if command -v pulseaudio >/dev/null && [ -f /etc/pulse/ubuntu-movil.pa ]; then
  pulseaudio --kill 2>/dev/null
  rm -f "$XDG_RUNTIME_DIR/pulse/pid" # el de una sesión que Android mató: su número ya es de otro proceso y pulseaudio no arranca
  pulseaudio --daemonize=yes --exit-idle-time=-1 -n -F /etc/pulse/ubuntu-movil.pa --disable-shm=yes \
    --log-target=file:/tmp/pulse.log && echo ">> sonido listo"
fi
if [ "$SESION" = gnome ]; then
  # Bus del sistema (lo necesita GNOME); configuración preparada por start.sh
  mkdir -p /run/dbus; rm -f /run/dbus/pid /run/dbus/system_bus_socket
  dbus-daemon --config-file=/etc/dbus-1/proot-system.conf --fork
  # GNOME en Wayland (experimental): sin servidor X ni gnome-session; sesion-wayland.sh dice READY
  [ "$PANTALLA" = wayland ] && exec dbus-run-session -- bash /root/sesion-wayland.sh
  dbus-launch --exit-with-session gnome-session --session=ubuntu > /tmp/session.log 2>&1 &
  # GNOME tarda: no decir "listo" hasta que la interfaz exista
  for i in $(seq 180); do grep -q "GNOME Shell started" /tmp/session.log && break; sleep 1; done
else
  dbus-launch --exit-with-session startxfce4 > /tmp/session.log 2>&1 &
fi
echo ">> sesión lanzada (modo rápido, sin PRoot)"
echo READY
wait
