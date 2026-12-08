set -e
# GNOME en Wayland (experimental): puente recibe los cuadros de gnome-shell por PipeWire. Sin recomendados: nada de
# pipewire-pulse, el sonido sigue con PulseAudio.
echo '>> Preparando GNOME en Wayland'
dpkg -s pipewire wireplumber >/dev/null 2>&1 || { apt-get update; apt-get install -y --no-install-recommends pipewire wireplumber; }
touch /root/.wayland-1-done
