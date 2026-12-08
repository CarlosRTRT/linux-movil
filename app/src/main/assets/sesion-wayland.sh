# Ubuntu Móvil: GNOME en Wayland (experimental, modo rápido). Sin servidor X: gnome-shell dibuja un monitor virtual sin
# pantalla y puente (build-support/wayland/puente.c) le pasa los cuadros a la app por PipeWire (WaylandActivity) y le
# devuelve toques y teclas. La lanza sesion-rapida.sh dentro de dbus-run-session, con las variables que dejó start.sh.
# TAM: resolución del monitor virtual (la de la pantalla del teléfono, en horizontal).
unset DISPLAY WAYLAND_DISPLAY
# Electron (VS Code) usa X11 si no se le dice: sin servidor X no abriría
export ELECTRON_OZONE_PLATFORM_HINT=auto
cd "$HOME"
# En Wayland Firefox solo tiene EGL, y Mesa presenta la Adreno (en /dev/kgsl, no en /dev/dri) como dispositivo "por
# software": Firefox dibujaría con la CPU. Se fuerza WebRender en la GPU. En X11 no cambia nada (va por GLX, acelerado).
[ -d /usr/lib/firefox/defaults/pref ] && printf '%s\n' 'pref("gfx.webrender.all", true);' \
  'pref("layers.acceleration.force-enabled", true);' > /usr/lib/firefox/defaults/pref/ubuntu-movil.js
# Sin copias: un mutter parchado (build-support/wayland/compila-mutter.sh) pinta en búferes que reserva la app. Solo si
# se compiló para la versión instalada (una actualización de Ubuntu lo deja de lado); si no, cuadros en memfd, con copia.
# COPIA=1 en /root/.sesion-env fuerza la copia (para comparar).
M=/opt/mutter-propio
if [ "$COPIA" != 1 ] && [ -e $M/lib/libmutter-14.so.0 ] && [ "$(cat $M/VERSION 2>/dev/null)" = "$(dpkg-query -W -f='${Version}' libmutter-14-0 2>/dev/null)" ]; then
  export UBUNTU_MOVIL_BUFERES=/tmp/vista-buf.sock
  MUTTER_LIB=$M/lib
  echo ">> presentación sin copias"
fi
LD_LIBRARY_PATH=$MUTTER_LIB gnome-shell --wayland --headless --virtual-monitor "${TAM:-1920x900}" --no-x11 >/tmp/session.log 2>&1 &
pipewire >/tmp/pipewire.log 2>&1 &
sleep 1; wireplumber >/tmp/wireplumber.log 2>&1 &
for i in $(seq 120); do gdbus call --session --dest org.freedesktop.DBus --object-path /org/freedesktop/DBus \
  --method org.freedesktop.DBus.NameHasOwner org.gnome.Mutter.ScreenCast 2>/dev/null | grep -q true && break; sleep 0.5; done
# Las apps que se lanzan por D-Bus (Archivos, la terminal) las arranca dbus-daemon con su propio entorno. Sin
# gnome-session nadie le pasa WAYLAND_DISPLAY (ni el resto): no abrían, y gnome-terminal salía con estado 10.
WAYLAND_DISPLAY=wayland-0 dbus-update-activation-environment --all
echo ">> GNOME en Wayland listo"
echo READY
# puente espera a la app (WaylandActivity) y entonces inicia la sesión de escritorio remoto
exec /root/puente >/tmp/puente.log 2>&1
