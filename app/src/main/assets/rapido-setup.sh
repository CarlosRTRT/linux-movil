# Ubuntu Móvil: prepara Ubuntu para el modo rápido (sin PRoot). Una sola vez, con PRoot. Ver docs/sin-proot.md.
set -e
if ! [ -f /usr/lib/aarch64-linux-gnu/fakechroot/libfakechroot.so ]; then
  echo ">> Instalando fakechroot"
  apt-get update -qq
  DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends fakechroot
fi
install -m 755 /root/ubuntu-movil-enlaces /usr/local/sbin/ubuntu-movil-enlaces
# Después de cada instalación con apt, convertir los enlaces absolutos nuevos (update-alternatives los crea así)
echo 'DPkg::Post-Invoke { "/usr/local/sbin/ubuntu-movil-enlaces || true"; };' > /etc/apt/apt.conf.d/99ubuntu-movil-enlaces
echo ">> Convirtiendo enlaces absolutos en relativos (puede tardar un minuto)"
/usr/local/sbin/ubuntu-movil-enlaces --todo
touch /root/.rapido-1-done
echo ">> Modo rápido preparado"
