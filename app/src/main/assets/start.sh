SESSION=${1:-xfce}
# x11: servidor X integrado (termux-x11, lo arranca la app) + GPU nativa. vnc: modo compatible.
# wayland: GNOME en Wayland sin servidor X (experimental, solo modo rápido; ver sesion-wayland.sh).
PANTALLA=${2:-vnc}
ZONA=${3:-}   # zona horaria del teléfono, p. ej. America/Costa_Rica
RELOJ=${4:-24h}

IDIOMA=${5:-}  # idioma del teléfono, p. ej. es_US
ANCHO=${6:-0}  # ancho del escritorio en píxeles (lo calcula la app con los ajustes de la pantalla)
GPU=${7:-0}    # 1: la app detectó una GPU Adreno y quiere usarla; 0: dibujar con la CPU
RAPIDO=${8:-0} # 1: modo rápido (XFCE sin PRoot): aquí solo se prepara; la app lanza la sesión (sesion-rapida.sh)
# Aceleración por GPU: pedida por la app y con los drivers de Mesa para Adreno instalados
USAR_GPU=0; [ "$GPU" = 1 ] && [ -f /root/.gpu-done ] && USAR_GPU=1

if [ -n "$ZONA" ] && [ -f "/usr/share/zoneinfo/$ZONA" ]; then
  ln -sf "/usr/share/zoneinfo/$ZONA" /etc/localtime; echo "$ZONA" > /etc/timezone
fi
# Idioma del teléfono si Ubuntu lo tiene (extras.sh instala el español); si no, inglés (C.UTF-8)
if [ -n "$IDIOMA" ] && locale -a 2>/dev/null | grep -qx "$IDIOMA.utf8"; then
  export LANG=$IDIOMA.UTF-8 LANGUAGE=$IDIOMA:${IDIOMA%%_*}
  # Fecha y hora con el formato del país donde está el teléfono (por su zona horaria): p. ej. es_US
  # no tiene "a. m./p. m." y GNOME mostraba 24 h aunque el teléfono use 12 h; es_CR sí los tiene.
  PAIS=$(awk -v z="$ZONA" '$3 == z { print $1 }' /usr/share/zoneinfo/zone.tab 2>/dev/null)
  L=${IDIOMA%%_*}_$PAIS
  [ -n "$PAIS" ] && locale -a | grep -qx "$L.utf8" && export LC_TIME=$L.UTF-8
fi

# El escritorio corre como usuario normal (sudo sin contraseña): GNOME, Archivos o Firefox se
# quejan como root. En proot los permisos son simulados: es por compatibilidad, no seguridad.
U=usuario; H=/home/$U
id $U >/dev/null 2>&1 || useradd -m -s /bin/bash $U
[ -d /etc/sudoers.d ] && { echo "$U ALL=(ALL) NOPASSWD:ALL" > /etc/sudoers.d/$U; chmod 440 /etc/sudoers.d/$U; }
export XDG_RUNTIME_DIR=/tmp/runtime-$U
# Firefox en proot: sellar su memoria compartida falla y aborta (MOZ_RELEASE_ASSERT de mHandle); sin
# sellos, su sandbox de contenido tampoco funciona y las pestañas se caen. Igual que proot-distro.
export MOZ_SHM_NO_SEALS=1 MOZ_DISABLE_CONTENT_SANDBOX=1
# Modo rápido: los sandbox seccomp de sus procesos auxiliares quieren su propio manejador de SIGSYS, que es del traductor
export MOZ_DISABLE_RDD_SANDBOX=1 MOZ_DISABLE_UTILITY_SANDBOX=1 MOZ_DISABLE_SOCKET_PROCESS_SANDBOX=1 MOZ_DISABLE_GMP_SANDBOX=1
mkdir -p $XDG_RUNTIME_DIR /root/.vnc; chown $U: $XDG_RUNTIME_DIR; chmod 700 $XDG_RUNTIME_DIR
# Grupos de Android sin nombre en Ubuntu: darles uno para que la terminal no avise
for g in $(id -G); do grep -q "^[^:]*:[^:]*:$g:" /etc/group || echo "android_$g:x:$g:" >> /etc/group; done

if [ "$PANTALLA" = x11 ] || [ "$PANTALLA" = wayland ]; then
  [ "$PANTALLA" = x11 ] && export DISPLAY=:0
  [ "$PANTALLA" = wayland ] || [ -S /tmp/.X11-unix/X0 ] || { echo "ERROR: el servidor X no está en marcha"; exit 1; }
  if [ $USAR_GPU = 1 ]; then
    # Driver OpenGL nativo de la Adreno (Mesa freedreno/KGSL)
    export MESA_LOADER_DRIVER_OVERRIDE=kgsl; echo ">> GPU Adreno activa"
    # Vulkan (y Zink, que GNOME usa) con nuestro Turnip si ya se descargó (turnip-setup.sh): espera a que la GPU
    # termine cada cuadro antes de presentarlo. Sin eso, parpadeo en ventanas y líneas a pantalla completa.
    T=/opt/mesa-propio/share/vulkan/icd.d/freedreno_icd.aarch64.json
    [ -f $T ] && export VK_DRIVER_FILES=$T
  else
    # Sin Adreno: OpenGL por CPU (llvmpipe). Se fuerza para no usar el Mesa de Adreno aunque esté instalado.
    unset MESA_LOADER_DRIVER_OVERRIDE; export LIBGL_ALWAYS_SOFTWARE=1
    echo ">> Sin GPU compatible: el escritorio se dibuja con la CPU (más lento)"
  fi
  # Vulkan presenta en el modo que pida cada app (GNOME: FIFO, con vsync). Antes se forzaba "immediate" porque con
  # FIFO GNOME se congelaba: era Zink esperando un vblank que descartaba (lo arregla gpu-select.so, tanda 7).
  # Sin compresión UBWC en cualquier Adreno: el servidor X lee los cuadros como memoria lineal y, comprimidos,
  # parpadean (lfdevs/mesa-for-android-container#99; visto en la 740 y en la 644 con GNOME). Sin ella va
  # estable y al mismo ritmo (S23: 270 FPS). En Wayland nadie los lee así: gpu-select.so la devuelve a GNOME y, en las
  # Adreno 7xx, a lo que GNOME abre.
  export FD_MESA_DEBUG=noubwc TU_DEBUG=noubwc
  [ "$PANTALLA" = x11 ] && echo ">> servidor X listo"
else
  export DISPLAY=:1
  rm -rf /tmp/.X1-lock /tmp/.X11-unix/X1
  # Contraseña nueva en cada arranque (la escribe la app): otras apps del móvil no pueden entrar
  vncpasswd -f < /root/.vnc/pass.txt > /root/.vnc/passwd; chmod 600 /root/.vnc/passwd
  Xtigervnc :1 -rfbport 5901 -localhost -SecurityTypes VncAuth -PasswordFile /root/.vnc/passwd \
    -geometry $(cat /root/.vnc/geometry 2>/dev/null || echo 1280x720) -depth 24 > /tmp/vnc.log 2>&1 &
  sleep 2
  echo ">> servidor VNC listo"
fi

# glycin (carga los íconos de GTK en sistemas recientes como Kali) aísla cada cargador con bubblewrap,
# que necesita espacios de nombres que proot no da: falla, GTK aborta y se cae la sesión. Sin bwrap
# glycin no arranca. Se reemplaza bwrap por uno que ejecuta el cargador sin aislamiento.
if [ -d /usr/libexec/glycin-loaders ] && ! grep -q 'Ubuntu Móvil' /usr/bin/bwrap 2>/dev/null; then
  [ -e /usr/bin/bwrap.distrib ] || dpkg-divert --local --rename --add /usr/bin/bwrap >/dev/null
  cat > /usr/bin/bwrap <<'EOF'
#!/bin/sh
# bwrap de Ubuntu Móvil: en proot no hay aislamiento posible; ejecuta el programa tal cual (el real: bwrap.distrib)
while [ $# -gt 0 ]; do
  case "$1" in
    --) shift; break ;;
    --unshare-*|--share-net|--die-with-parent|--new-session|--as-pid-1|--clearenv) shift ;;
    --setenv) case "$3" in /tmp-*) export "$2=/tmp" ;; *) export "$2=$3" ;; esac; shift 3 ;;
    --chdir) cd "$2" || exit 1; shift 2 ;;
    --bind|--bind-try|--ro-bind|--ro-bind-try|--dev-bind|--dev-bind-try|--symlink|--file|--bind-data|--ro-bind-data|--chmod) shift 3 ;;
    --*) shift 2 ;;
    *) break ;;
  esac
done
exec "$@"
EOF
  chmod 755 /usr/bin/bwrap
fi

# Arranques automáticos que en el móvil solo gastan CPU o fallan sin hardware.
# xscreensaver además bloquearía la pantalla y el usuario no tiene contraseña para desbloquearla.
mkdir -p $H/.config/autostart
for a in tracker-miner-fs-3 update-notifier ubuntu-advantage-notification geoclue-demo-agent \
         spice-vdagent xscreensaver org.gnome.SettingsDaemon.Rfkill org.gnome.SettingsDaemon.Power \
         org.gnome.SettingsDaemon.UsbProtection org.gnome.SettingsDaemon.Wwan; do
  printf '[Desktop Entry]\nType=Application\nHidden=true\n' > $H/.config/autostart/$a.desktop
done
# Navegador de XFCE (ícono del panel): Firefox, si el usuario no eligió otro
if command -v firefox >/dev/null && [ ! -f $H/.config/xfce4/helpers.rc ]; then
  mkdir -p $H/.config/xfce4; echo WebBrowser=firefox > $H/.config/xfce4/helpers.rc
fi
chown -R $U: $H/.config

# `gpu <programa>`: lanza un programa con la GPU del teléfono.
# x11: driver GL nativo de la Adreno (kgsl), algo más directo que Zink, que es lo que usa GNOME.
# vnc: virgl (la app arranca su servidor); cada cuadro se copia de vuelta, solo compensa en 3D.
if [ "$PANTALLA" != vnc ] && [ $USAR_GPU = 1 ]; then
  printf '#!/bin/sh\n# Ejecuta un programa con la GPU de la Adreno\nunset LIBGL_ALWAYS_SOFTWARE\nexport MESA_LOADER_DRIVER_OVERRIDE=kgsl\nexec "$@"\n' > /usr/local/bin/gpu
elif [ "$PANTALLA" != vnc ]; then
  printf '#!/bin/sh\necho "gpu: este teléfono no tiene una GPU Adreno compatible; se usa la CPU" >&2\nexec "$@"\n' > /usr/local/bin/gpu
else
  printf '#!/bin/sh\n# Ejecuta un programa con la GPU del teléfono (virgl) si está disponible\n[ -S /tmp/.virgl_test ] && export GALLIUM_DRIVER=virpipe\nexec "$@"\n' > /usr/local/bin/gpu
fi
chmod +x /usr/local/bin/gpu

# Sonido: PulseAudio con una salida «Android» que escribe PCM (16 bits, 48 kHz, estéreo) en /tmp/.audio-pipe; la app
# la lee y la reproduce con AudioTrack (Audio.kt). Sin memoria compartida: entre procesos de PRoot no funciona bien.
if command -v pulseaudio >/dev/null; then
  cat > /etc/pulse/ubuntu-movil.pa <<'PA'
load-module module-native-protocol-unix auth-anonymous=1
load-module module-pipe-sink file=/tmp/.audio-pipe sink_name=android format=s16le rate=48000 channels=2 sink_properties=device.description=Android
set-default-sink android
PA
fi
sonido() { # $1: cómo lanzar como el usuario (runuser con PRoot; nada en modo rápido)
  command -v pulseaudio >/dev/null || return 0
  $1 env XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR HOME=$H pulseaudio --kill 2>/dev/null
  rm -f "$XDG_RUNTIME_DIR/pulse/pid" # el de una sesión que Android mató: su número ya es de otro proceso y pulseaudio no arranca
  $1 env XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR HOME=$H pulseaudio --daemonize=yes --exit-idle-time=-1 -n \
    -F /etc/pulse/ubuntu-movil.pa --disable-shm=yes --log-target=file:/tmp/pulse.log && echo ">> sonido listo"
}

# Modo rápido: guardar las variables de la sesión para sesion-rapida.sh (la lanza la app sin PRoot) y terminar
modo_rapido() {
  export -p | grep -E '^declare -x (DISPLAY|XDG_[A-Z_]+|GNOME_SHELL_SESSION_MODE|LD_PRELOAD|LANG|LANGUAGE|LC_TIME|MOZ_[A-Z_]+|MESA_[A-Z_]+|LIBGL_ALWAYS_SOFTWARE|FD_MESA_DEBUG|TU_DEBUG|VK_DRIVER_FILES)=' > /tmp/sesion-rapida.env
  [ -n "$ZONA" ] && echo "export TZ=$ZONA" >> /tmp/sesion-rapida.env
  echo "export SESION=$SESSION PANTALLA=$PANTALLA" >> /tmp/sesion-rapida.env
  echo ">> preparado para el modo rápido"
  exit 0
}

if [ "$SESSION" = gnome ]; then
  # Animaciones solo con la GPU (por CPU/VNC van a tirones). Sin la extensión de iconos de escritorio
  # (corre su propio proceso). Sin bloqueo ni apagado de pantalla.
  ANIM=false; [ "$PANTALLA" != vnc ] && [ $USAR_GPU = 1 ] && ANIM=true
  O=/usr/share/glib-2.0/schemas/99_ubuntu-movil.gschema.override
  printf '%s\n' '[org.gnome.desktop.interface]' "enable-animations=$ANIM" \
    '[org.gnome.desktop.screensaver]' 'lock-enabled=false' \
    '[org.gnome.desktop.session]' 'idle-delay=uint32 0' \
    '[org.gnome.desktop.search-providers]' 'disable-external=true' \
    '[org.gnome.desktop.lockdown]' 'disable-lock-screen=true' \
    '[org.gnome.shell]' "disabled-extensions=['ding@rastersoft.com']" \
    '[org.gnome.shell:ubuntu]' "favorite-apps=['firefox.desktop', 'org.gnome.Nautilus.desktop', 'org.gnome.Terminal.desktop']" > /tmp/override
  cmp -s /tmp/override $O || { mv /tmp/override $O; glib-compile-schemas /usr/share/glib-2.0/schemas; }
  # Reloj 12/24 h como el teléfono. Va como ajuste del usuario, no en el override: en español el valor
  # por defecto viene traducido a '24h' y le gana al override.
  runuser -u $U -- env HOME=$H dbus-run-session -- gsettings set org.gnome.desktop.interface clock-format "$RELOJ"
  # Sin systemd: que GNOME no busque logind ni sesiones de systemd
  rm -rf /run/systemd/seats
  # rfkill y power no tienen hardware que manejar en proot y tumbarían la sesión
  sed -i 's/org.gnome.SettingsDaemon.Rfkill;//; s/org.gnome.SettingsDaemon.Power;//' /usr/share/gnome-session/sessions/ubuntu.session
  # Bus del sistema: sin <user>, dbus no intenta soltar privilegios (Android no lo permite)
  sed '/<user>/d' /usr/share/dbus-1/system.conf > /etc/dbus-1/proot-system.conf
  mkdir -p /run/dbus; rm -f /run/dbus/pid /run/dbus/system_bus_socket
  # (en modo rápido lo arranca sesion-rapida.sh: lanzado aquí, moriría con PRoot al terminar este script)
  [ "$RAPIDO" = 1 ] || dbus-daemon --config-file=/etc/dbus-1/proot-system.conf --fork
  # Servicios que en proot no arrancan: GNOME esperaba 25 s a que caducara cada intento.
  # Sin su archivo de activación, dbus responde "no existe" al instante.
  for s in system-services/org.freedesktop.UPower system-services/org.freedesktop.PackageKit \
           system-services/org.freedesktop.ColorManager system-services/org.freedesktop.Accounts \
           services/org.gtk.vfs.UDisks2VolumeMonitor; do
    [ -f /usr/share/dbus-1/$s.service ] && mv /usr/share/dbus-1/$s.service /usr/share/dbus-1/$s.service.off
  done
  export XDG_CURRENT_DESKTOP=ubuntu:GNOME XDG_SESSION_DESKTOP=ubuntu XDG_SESSION_TYPE=$([ "$PANTALLA" = wayland ] && echo wayland || echo x11) GNOME_SHELL_SESSION_MODE=ubuntu
  # GNOME y las apps dibujan con kgsl (GL nativo de la Adreno). gpu-select.so ajusta cada proceso: a
  # gnome-shell le activa la importación de dmabuf (las ventanas del servidor X) y le oculta las
  # extensiones de vblank.
  if [ "$PANTALLA" != vnc ] && [ $USAR_GPU = 1 ]; then
    mv /root/gpu-select.so /usr/local/lib/gpu-select.so
    export LD_PRELOAD=/usr/local/lib/gpu-select.so
  else
    rm -f /root/gpu-select.so
  fi
  # Variables de prueba sin recompilar la app
  if [ -f /root/.session-env ]; then . /root/.session-env; echo ">> variables de prueba: $(tr '\n' ' ' < /root/.session-env)"; fi
  [ "$RAPIDO" = 1 ] && modo_rapido
  sonido "runuser -u $U --"
  cd $H; runuser -u $U -- dbus-launch --exit-with-session gnome-session --session=ubuntu > /tmp/session.log 2>&1 &
else
  # Sin compositor: por VNC no aporta nada y cuesta CPU; con termux-x11 deja la pantalla negra
  sed -i 's/^use_compositing=true/use_compositing=false/' /usr/share/xfwm4/defaults
  # Escala 2 con la resolución nativa del teléfono (2500 px o más de ancho): a 1 todo se ve diminuto. GTK
  # solo admite escalas enteras. Es el valor por defecto del sistema: se cambia en Configuración > Apariencia.
  ESCALA=1; [ "${ANCHO:-0}" -ge 2500 ] && ESCALA=2
  XS=/etc/xdg/xfce4/xfconf/xfce-perchannel-xml/xsettings.xml
  if [ -f $XS ]; then
    sed -i '/movil-escala/d' $XS
    if grep -q 'name="WindowScalingFactor"' $XS; then # Ubuntu ya la define (a 1): cambiar su valor
      sed -i "s|\(name=\"WindowScalingFactor\" type=\"int\" value=\"\)[0-9]*\"|\1$ESCALA\"|" $XS
    else # Kali no: agregarla
      sed -i "0,/<channel name=\"xsettings\"[^>]*>/s||&\n  <property name=\"Gdk\" type=\"empty\"><property name=\"WindowScalingFactor\" type=\"int\" value=\"$ESCALA\"/></property><!-- movil-escala -->|" $XS
    fi
  fi
  # Bordes de ventana a juego: la variante HiDPI del tema de xfwm4 (si el sistema la trae).
  # Kali lo define en /etc/xdg; Ubuntu en /usr/share/xfwm4/defaults.
  hidpi() { # tema actual -> variante para la escala elegida
    B=${1%-xHiDPI}; B=${B%-xhdpi}; N=$B
    if [ $ESCALA = 2 ]; then for v in "$B-xHiDPI" "$B-xhdpi"; do [ -d "/usr/share/themes/$v" ] && N=$v; done; fi
    echo "$N"
  }
  W4=/etc/xdg/xfce4/xfconf/xfce-perchannel-xml/xfwm4.xml
  TEMA=$(sed -n 's/.*name="theme" type="string" value="\([^"]*\)".*/\1/p' $W4 2>/dev/null | head -1)
  [ -n "$TEMA" ] && sed -i "s|name=\"theme\" type=\"string\" value=\"$TEMA\"|name=\"theme\" type=\"string\" value=\"$(hidpi "$TEMA")\"|" $W4
  TEMA=$(sed -n 's/^theme=//p' /usr/share/xfwm4/defaults 2>/dev/null)
  [ -n "$TEMA" ] && sed -i "s|^theme=.*|theme=$(hidpi "$TEMA")|" /usr/share/xfwm4/defaults
  # Fondo de pantalla: XFCE lo asigna por nombre de monitor y el nuestro se llama "builtin". Kali lo trae
  # en el formato viejo (monitor0..4), que no logra migrar, y el fondo quedaba negro. Se agrega el
  # nuestro con la misma imagen (solo si el archivo define una).
  for f in /etc/xdg/xfce4/xfconf/xfce-perchannel-xml/xfce4-desktop.xml $H/.config/xfce4/xfconf/xfce-perchannel-xml/xfce4-desktop.xml; do
    IMG=$(grep -m1 -oE '/usr/share/backgrounds/[^"]+' "$f" 2>/dev/null) || continue
    grep -q monitorbuiltin "$f" || sed -i "0,/<property name=\"screen0\" type=\"empty\">/s||&<property name=\"monitorbuiltin\" type=\"empty\"><property name=\"workspace0\" type=\"empty\"><property name=\"last-image\" type=\"string\" value=\"$IMG\"/><property name=\"image-style\" type=\"int\" value=\"5\"/></property></property>|" "$f"
  done
  # (también la configuración del sistema: Kali trae el compositor activado en /etc/xdg)
  sed -i 's/"use_compositing" type="bool" value="true"/"use_compositing" type="bool" value="false"/' \
    $H/.config/xfce4/xfconf/xfce-perchannel-xml/xfwm4.xml /etc/xdg/xfce4/xfconf/xfce-perchannel-xml/xfwm4.xml 2>/dev/null
  [ "$RAPIDO" = 1 ] && modo_rapido
  sonido "runuser -u $U --"
  cd $H; runuser -u $U -- dbus-launch --exit-with-session startxfce4 > /tmp/session.log 2>&1 &
fi

echo ">> sesión lanzada"
if [ "$PANTALLA" = vnc ]; then
  # noVNC "pega" un toque al anterior si cae a <50 px y <1 s (para dobles toques). Con el escritorio
  # escalado al móvil eso son ~4 entradas de menú: los toques cercanos iban al sitio equivocado.
  sed -i -E 's/^const DOUBLE_TAP_TIMEOUT = [0-9]+;/const DOUBLE_TAP_TIMEOUT = 400;/; s/^const DOUBLE_TAP_THRESHOLD = [0-9]+;/const DOUBLE_TAP_THRESHOLD = 12;/' /usr/share/novnc/core/rfb.js
  websockify --web /usr/share/novnc 127.0.0.1:6080 127.0.0.1:5901 > /tmp/ws.log 2>&1 &
  for i in $(seq 30); do (exec 3<>/dev/tcp/127.0.0.1/6080) 2>/dev/null && break; sleep 1; done
  (exec 3<>/dev/tcp/127.0.0.1/6080) 2>/dev/null || { echo "ERROR: el visor (websockify) no arrancó"; tail -3 /tmp/ws.log; exit 1; }
fi
# GNOME dibuja por software y tarda: no decir "listo" hasta que la interfaz exista
if [ "$SESSION" = gnome ]; then
  for i in $(seq 180); do grep -q "GNOME Shell started" /tmp/session.log && break; sleep 1; done
fi
echo READY
wait
