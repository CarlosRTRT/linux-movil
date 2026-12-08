# Prototipo GNOME en Wayland: gnome-shell sin pantalla (monitor virtual) + PipeWire + puente, todo en un bus de sesión.
# Uso dentro de Ubuntu (modo rápido), con el bus de sistema ya levantado:
#   setsid dbus-run-session -- bash sesion.sh </dev/null >/dev/null 2>&1 &
# Después, en la app (debug): am start -n com.coddily.ubuntu/.MainActivity --ez wayland true
export XDG_RUNTIME_DIR=/tmp/w4run HOME=/home/usuario XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=GNOME
export LD_PRELOAD=/usr/local/lib/gpu-select.so
unset DISPLAY WAYLAND_DISPLAY
cd /home/usuario
# Firefox, como en start.sh: memoria compartida sin sellos y sin los sandbox seccomp (el SIGSYS es del traductor)
export MOZ_SHM_NO_SEALS=1 MOZ_DISABLE_CONTENT_SANDBOX=1 MOZ_DISABLE_RDD_SANDBOX=1 MOZ_DISABLE_UTILITY_SANDBOX=1 \
  MOZ_DISABLE_SOCKET_PROCESS_SANDBOX=1 MOZ_DISABLE_GMP_SANDBOX=1
# En Wayland Firefox solo tiene EGL, y Mesa presenta la Adreno (en /dev/kgsl, no en /dev/dri) como dispositivo "por
# software": Firefox dibujaría con la CPU. Se fuerza WebRender en la GPU. En X11 no cambia nada (va por GLX, acelerado).
[ -d /usr/lib/firefox/defaults/pref ] && printf '%s\n' 'pref("gfx.webrender.all", true);' \
  'pref("layers.acceleration.force-enabled", true);' > /usr/lib/firefox/defaults/pref/ubuntu-movil.js
# Sin copias: mutter parchado (compila-mutter.sh) pide sus búferes a la app; sin él, cuadros en memfd con copia
if [ -e /opt/mutter-propio/lib/libmutter-14.so.0 ] && [ "$COPIA" != 1 ]; then  # COPIA=1: forzar memfd (para comparar)
  export UBUNTU_MOVIL_BUFERES=/tmp/vista-buf.sock
  MUTTER_LIB=/opt/mutter-propio/lib
fi
LD_LIBRARY_PATH=$MUTTER_LIB gnome-shell --wayland --headless --virtual-monitor ${TAM:-1544x720} --no-x11 >/tmp/w4.log 2>&1 &
pipewire >/tmp/w4-pw.log 2>&1 &
sleep 1; wireplumber >/tmp/w4-wp.log 2>&1 &
for i in $(seq 60); do gdbus call --session --dest org.freedesktop.DBus --object-path /org/freedesktop/DBus \
  --method org.freedesktop.DBus.NameHasOwner org.gnome.Mutter.ScreenCast 2>/dev/null | grep -q true && break; sleep 0.5; done
# Las apps que se lanzan por D-Bus (Archivos, la terminal) las arranca dbus-daemon con su propio entorno. Sin
# gnome-session nadie le pasa WAYLAND_DISPLAY (ni el resto): no abrían, y gnome-terminal salía con estado 10.
WAYLAND_DISPLAY=wayland-0 dbus-update-activation-environment --all
sleep 2
exec ${PUENTE:-/root/w4/puente} >/tmp/w4-puente.log 2>&1
