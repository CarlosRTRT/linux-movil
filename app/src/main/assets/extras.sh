set -e
export DEBIAN_FRONTEND=noninteractive
echo '>> Instalando sudo, Firefox y el idioma español'
apt-get update
apt-get install -y --no-install-recommends sudo curl ca-certificates gpg

# Firefox de Mozilla (repositorio APT oficial): el de Ubuntu es un snap, y snap no funciona en proot.
# Pasos de https://support.mozilla.org/kb/install-firefox-linux
install -d -m 0755 /etc/apt/keyrings
K=/etc/apt/keyrings/packages.mozilla.org.asc
curl -fsSL https://packages.mozilla.org/apt/repo-signing-key.gpg -o $K
# Carpeta de gpg temporal: en Kali /root/.gnupg no existe y gpg aborta
FP=$(gpg --homedir "$(mktemp -d)" -n -q --import --import-options import-show $K | awk '/pub/{getline; gsub(/^ +| +$/,""); print}')
[ "$FP" = 35BAA0B33E9EB396F59CA838C0BA5CE6DC6315A3 ] || { echo "ERROR: la clave de Mozilla no coincide ($FP)"; exit 1; }
echo "deb [signed-by=$K] https://packages.mozilla.org/apt mozilla main" > /etc/apt/sources.list.d/mozilla.list
# Que apt prefiera el de Mozilla al paquete de Ubuntu (que solo instala el snap)
printf 'Package: *\nPin: origin packages.mozilla.org\nPin-Priority: 1000\n' > /etc/apt/preferences.d/mozilla
apt-get update
apt-get install -y firefox firefox-l10n-es-mx
# Español (start.sh lo usa si el teléfono está en español). Ubuntu: paquetes de idioma (traducciones +
# locales es_*). Debian/Kali: las traducciones ya vienen en cada paquete; solo faltan los locales es_*.
. /etc/os-release
if [ "$ID" = ubuntu ]; then
  apt-get install -y --no-install-recommends locales language-pack-es language-pack-gnome-es
else
  apt-get install -y --no-install-recommends locales
  sed -i -E 's/^# *(es_[A-Z]+\.UTF-8 UTF-8)/\1/' /etc/locale.gen
  locale-gen
fi
touch /root/.extras-2-done
echo '>> sudo, Firefox y español listos'
