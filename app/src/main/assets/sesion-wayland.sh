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
# es el de la versión instalada; si no, cuadros en memfd, con copia.
# COPIA=1 en /root/.sesion-env fuerza la copia (para comparar).
M=/opt/mutter-propio
V=$(dpkg-query -W -f='${Version}' libmutter-14-0 2>/dev/null)
# Uno por versión de Ubuntu en el release «mutter-propio» del repo: se baja el de la versión instalada si falta (tras
# una actualización de Ubuntu, en cuanto se publique el suyo). Sin red o sin archivo para esa versión, sigue con copia.
if [ "$COPIA" != 1 ] && [ -n "$V" ] && [ "$(cat $M/VERSION 2>/dev/null)" != "$V" ]; then
  U=https://github.com/CarlosRTRT/linux-movil/releases/download/mutter-propio/mutter-propio_$(echo "$V" | tr '~+:' '...')_arm64.tar.gz
  if curl -fsL --retry 2 -m 120 -o /tmp/mutter.tgz "$U" &&
     [ "$(curl -fsL -m 20 "$U.sha256" | cut -d' ' -f1)" = "$(sha256sum /tmp/mutter.tgz | cut -d' ' -f1)" ]; then
    rm -rf $M; tar --no-same-owner -xzf /tmp/mutter.tgz -C /opt && echo ">> mutter sin copias descargado ($V)"
  fi
  rm -f /tmp/mutter.tgz
fi
if [ "$COPIA" != 1 ] && [ -e $M/lib/libmutter-14.so.0 ] && [ "$(cat $M/VERSION 2>/dev/null)" = "$V" ]; then
  export UBUNTU_MOVIL_BUFERES=/tmp/vista-buf.sock
  MUTTER_LIB=$M/lib
  echo ">> presentación sin copias"
fi
# puente ve GNOME por una sesión de escritorio remoto: GNOME mostraría «compartiendo pantalla» todo el rato y tocar ese
# indicador la corta (pantalla negra). Una extensión mínima lo oculta.
X=ubuntu-movil@coddily.com
mkdir -p /usr/share/gnome-shell/extensions/$X
printf '%s\n' "{\"uuid\": \"$X\", \"name\": \"Ubuntu Móvil\", \"description\": \"Oculta el indicador de pantalla compartida (la app ve GNOME así)\", \"shell-version\": [\"46\"]}" \
  > /usr/share/gnome-shell/extensions/$X/metadata.json
cat > /usr/share/gnome-shell/extensions/$X/extension.js <<'JS'
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

export default class extends Extension {
    enable() {
        const i = Main.panel.statusArea.screenSharing;
        if (!i) return;
        i._onNewHandle = () => {};
        i._handles.clear();
        i.hide();
    }
    disable() {
        delete Main.panel.statusArea.screenSharing?._onNewHandle;
    }
}
JS
# GNOME deja esta marca al arrancar y la quita al minuto: si sigue ahí cree que la sesión anterior se cayó y apaga las
# extensiones. Detener el escritorio mata todo de golpe, así que casi siempre queda.
rm -f "$XDG_RUNTIME_DIR/gnome-shell-disable-extensions"
E=$(gsettings get org.gnome.shell enabled-extensions)
case "$E" in
  *$X*) ;;
  *"[]") gsettings set org.gnome.shell enabled-extensions "['$X']" ;;
  *) gsettings set org.gnome.shell enabled-extensions "${E%]}, '$X']" ;;
esac
# Teclado: con «us» las teclas de la app (WaylandActivity, Teclado.kt) no pueden escribir ñ ni tildes: mutter solo
# pulsa lo que está en la distribución. us+altgr-intl es igual a us para un teclado físico y además tiene á é í ó ú ü
# ñ € ¿ « » en AltGr. Solo si sigue la de fábrica: si el usuario eligió otra, se respeta.
[ "$(gsettings get org.gnome.desktop.input-sources sources)" = "[('xkb', 'us')]" ] &&
  gsettings set org.gnome.desktop.input-sources sources "[('xkb', 'us+altgr-intl')]"
LD_LIBRARY_PATH=$MUTTER_LIB gnome-shell --wayland --headless --virtual-monitor "${TAM:-1920x900}" >/tmp/session.log 2>&1 &
pipewire >/tmp/pipewire.log 2>&1 &
sleep 1; wireplumber >/tmp/wireplumber.log 2>&1 &
for i in $(seq 120); do gdbus call --session --dest org.freedesktop.DBus --object-path /org/freedesktop/DBus \
  --method org.freedesktop.DBus.NameHasOwner org.gnome.Mutter.ScreenCast 2>/dev/null | grep -q true && break; sleep 0.5; done
# Las apps que se lanzan por D-Bus (Archivos, la terminal) las arranca dbus-daemon con su propio entorno. Sin
# gnome-session nadie le pasa WAYLAND_DISPLAY (ni el resto): no abrían, y gnome-terminal salía con estado 10.
# Xwayland (apps solo de X11): mutter lo arranca y les da DISPLAY y XAUTHORITY a las apps que lanza él; a las de D-Bus
# se los pasa gnome-session, que aquí no está.
for i in $(seq 20); do X=$(pgrep -a Xwayland | head -1); [ -n "$X" ] && break; sleep 0.25; done
[ -n "$X" ] && export DISPLAY=$(echo "$X" | grep -o " :[0-9]*" | head -1 | tr -d " ") \
  XAUTHORITY=$(echo "$X" | grep -o "\-auth [^ ]*" | cut -d" " -f2)
# La escala y el DPI de las apps X11 (sin esto GIMP y demás salen a la mitad de tamaño) los publica gsd-xsettings, que
# en GNOME arranca systemd cuando aparece Xwayland
[ -n "$X" ] && /usr/libexec/gsd-xsettings >/tmp/gsd-xsettings.log 2>&1 &
WAYLAND_DISPLAY=wayland-0 dbus-update-activation-environment --all
echo ">> GNOME en Wayland listo"
echo READY
# puente espera a la app (WaylandActivity) y entonces inicia la sesión de escritorio remoto
exec /root/puente >/tmp/puente.log 2>&1
