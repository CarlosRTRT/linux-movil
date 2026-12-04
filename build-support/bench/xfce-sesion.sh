# Sesión XFCE con las mismas variables que start.sh (x11, GPU Adreno 740, es_US). Mide cuándo aparecen panel y escritorio.
M=$1
export DISPLAY=:0 HOME=/home/usuario USER=usuario LOGNAME=usuario XDG_RUNTIME_DIR=/tmp/runtime-usuario
export LANG=es_US.UTF-8 LANGUAGE=es_US:es LC_TIME=es_CR.UTF-8 TZ=America/Costa_Rica  # (sin PRoot: necesitan /usr/lib/locale/<idioma>.utf8, ver docs)
export MESA_LOADER_DRIVER_OVERRIDE=kgsl MESA_VK_WSI_PRESENT_MODE=immediate FD_MESA_DEBUG=noubwc TU_DEBUG=noubwc
export MOZ_SHM_NO_SEALS=1 MOZ_DISABLE_CONTENT_SANDBOX=1
mkdir -p $XDG_RUNTIME_DIR; chmod 700 $XDG_RUNTIME_DIR; cd $HOME
ms() { echo $(( ($(date +%s%N) - $1) / 1000000 )); }
s=$(date +%s%N)
PRE=; [ -f /root/.traza ] && PRE="strace -f -o /tmp/sesion-st.txt"   # depuración
setsid $PRE dbus-launch --exit-with-session startxfce4 > /tmp/session-$M.log 2>&1 < /dev/null &
p=; d=
for i in $(seq 1 300); do
  [ -z "$p" ] && xdotool search --class xfce4-panel >/dev/null 2>&1 && { p=$(ms $s); echo "[$M] panel visible: $p ms"; }
  [ -z "$d" ] && xdotool search --class xfdesktop >/dev/null 2>&1 && { d=$(ms $s); echo "[$M] escritorio (xfdesktop): $d ms"; }
  [ -n "$p" ] && [ -n "$d" ] && break; sleep 0.1
done

echo "[$M] procesos de la sesión: $(pgrep -c -f 'xfce4|xfwm4|xfdesktop|Thunar|xfconfd')"
echo READY
wait   # la app (gancho «sesion») espera aquí mientras dure la sesión
