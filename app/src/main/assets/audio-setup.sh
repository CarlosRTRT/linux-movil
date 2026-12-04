# Ubuntu Móvil: instala PulseAudio (una vez, con PRoot). El sonido sale por una tubería que la app lee y reproduce
# con AudioTrack (ver Audio.kt); la configuración la escribe start.sh en cada arranque.
set -e
if ! command -v pulseaudio >/dev/null || ! command -v pactl >/dev/null; then
  echo ">> Instalando PulseAudio (sonido)"
  apt-get update -qq || true
  DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends pulseaudio pulseaudio-utils
fi
touch /root/.audio-1-done
echo ">> Sonido preparado"
