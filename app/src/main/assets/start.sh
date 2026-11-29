SESSION=${1:-xfce}
export DISPLAY=:1 XDG_RUNTIME_DIR=/tmp/runtime-root
mkdir -p $XDG_RUNTIME_DIR /root/.vnc; chmod 700 $XDG_RUNTIME_DIR
rm -rf /tmp/.X1-lock /tmp/.X11-unix/X1
# Grupos de Android sin nombre en Ubuntu: darles uno para que la terminal no avise
for g in $(id -G); do grep -q "^[^:]*:[^:]*:$g:" /etc/group || echo "android_$g:x:$g:" >> /etc/group; done
# Contraseña nueva en cada arranque (la escribe la app): otras apps del móvil no pueden entrar
vncpasswd -f < /root/.vnc/pass.txt > /root/.vnc/passwd; chmod 600 /root/.vnc/passwd
Xtigervnc :1 -rfbport 5901 -localhost -SecurityTypes VncAuth -PasswordFile /root/.vnc/passwd \
  -geometry $(cat /root/.vnc/geometry 2>/dev/null || echo 1280x720) -depth 24 > /tmp/vnc.log 2>&1 &
sleep 2
echo ">> servidor VNC listo"

# Arranques automáticos que en el móvil solo gastan CPU o fallan sin hardware.
# xscreensaver además bloquearía la pantalla y root no tiene contraseña para desbloquearla.
mkdir -p /root/.config/autostart
for a in tracker-miner-fs-3 update-notifier ubuntu-advantage-notification geoclue-demo-agent \
         spice-vdagent xscreensaver org.gnome.SettingsDaemon.Rfkill org.gnome.SettingsDaemon.Power \
         org.gnome.SettingsDaemon.UsbProtection org.gnome.SettingsDaemon.Wwan; do
  printf '[Desktop Entry]\nType=Application\nHidden=true\n' > /root/.config/autostart/$a.desktop
done

# GPU del teléfono vía virgl (la app arranca el servidor). Medido en S23: 8-22x más rápida en 3D
# pesado, pero cada cuadro mostrado se copia de vuelta: en 2D ligero pierde contra la CPU y con
# GNOME entero no arranca antes y deja media pantalla negra. Así que el escritorio va por CPU
# y `gpu <programa>` lanza apps 3D (juegos, Blender, WebGL…) con la GPU.
printf '#!/bin/sh\n# Ejecuta un programa con la GPU del teléfono (virgl) si está disponible\n[ -S /tmp/.virgl_test ] && export GALLIUM_DRIVER=virpipe\nexec "$@"\n' > /usr/local/bin/gpu
chmod +x /usr/local/bin/gpu

if [ "$SESSION" = gnome ]; then
  # Velocidad: todo se dibuja por software, así que nada de animaciones ni de la extensión de
  # iconos de escritorio (corre su propio proceso). Sin bloqueo ni apagado de pantalla.
  O=/usr/share/glib-2.0/schemas/99_ubuntu-movil.gschema.override
  if [ ! -f $O ]; then
    printf '%s\n' '[org.gnome.desktop.interface]' 'enable-animations=false' \
      '[org.gnome.desktop.screensaver]' 'lock-enabled=false' \
      '[org.gnome.desktop.session]' 'idle-delay=uint32 0' \
      '[org.gnome.desktop.search-providers]' 'disable-external=true' \
      '[org.gnome.shell]' "disabled-extensions=['ding@rastersoft.com']" > $O
    glib-compile-schemas /usr/share/glib-2.0/schemas
  fi
  # Sin systemd: que GNOME no busque logind ni sesiones de systemd
  rm -rf /run/systemd/seats
  # rfkill y power no tienen hardware que manejar en proot y tumbarían la sesión
  sed -i 's/org.gnome.SettingsDaemon.Rfkill;//; s/org.gnome.SettingsDaemon.Power;//' /usr/share/gnome-session/sessions/ubuntu.session
  # Bus del sistema: sin <user>, dbus no intenta soltar privilegios (Android no lo permite)
  sed '/<user>/d' /usr/share/dbus-1/system.conf > /etc/dbus-1/proot-system.conf
  mkdir -p /run/dbus; rm -f /run/dbus/pid /run/dbus/system_bus_socket
  dbus-daemon --config-file=/etc/dbus-1/proot-system.conf --fork
  export XDG_CURRENT_DESKTOP=ubuntu:GNOME XDG_SESSION_DESKTOP=ubuntu XDG_SESSION_TYPE=x11 GNOME_SHELL_SESSION_MODE=ubuntu
  dbus-launch --exit-with-session gnome-session --session=ubuntu > /tmp/session.log 2>&1 &
else
  # Sin compositor: por VNC no aporta nada y cuesta CPU en cada repintado
  sed -i 's/^use_compositing=true/use_compositing=false/' /usr/share/xfwm4/defaults
  dbus-launch --exit-with-session startxfce4 > /tmp/session.log 2>&1 &
fi

echo ">> sesión lanzada"
# noVNC "pega" un toque al anterior si cae a <50 px y <1 s (para dobles toques). Con el escritorio
# escalado al móvil eso son ~4 entradas de menú: los toques cercanos iban al sitio equivocado.
sed -i -E 's/^const DOUBLE_TAP_TIMEOUT = [0-9]+;/const DOUBLE_TAP_TIMEOUT = 400;/; s/^const DOUBLE_TAP_THRESHOLD = [0-9]+;/const DOUBLE_TAP_THRESHOLD = 12;/' /usr/share/novnc/core/rfb.js
websockify --web /usr/share/novnc 127.0.0.1:6080 127.0.0.1:5901 > /tmp/ws.log 2>&1 &
for i in $(seq 30); do (exec 3<>/dev/tcp/127.0.0.1/6080) 2>/dev/null && break; sleep 1; done
(exec 3<>/dev/tcp/127.0.0.1/6080) 2>/dev/null || { echo "ERROR: el visor (websockify) no arrancó"; tail -3 /tmp/ws.log; exit 1; }
# GNOME dibuja por software y tarda: no decir "listo" hasta que la interfaz exista
if [ "$SESSION" = gnome ]; then
  for i in $(seq 180); do grep -q "GNOME Shell started" /tmp/session.log && break; sleep 1; done
fi
echo READY
wait
