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
FP=$(gpg -n -q --import --import-options import-show $K | awk '/pub/{getline; gsub(/^ +| +$/,""); print}')
[ "$FP" = 35BAA0B33E9EB396F59CA838C0BA5CE6DC6315A3 ] || { echo "ERROR: la clave de Mozilla no coincide ($FP)"; exit 1; }
echo "deb [signed-by=$K] https://packages.mozilla.org/apt mozilla main" > /etc/apt/sources.list.d/mozilla.list
# Que apt prefiera el de Mozilla al paquete de Ubuntu (que solo instala el snap)
printf 'Package: *\nPin: origin packages.mozilla.org\nPin-Priority: 1000\n' > /etc/apt/preferences.d/mozilla
apt-get update
apt-get install -y firefox firefox-l10n-es-mx
# Español para Ubuntu y GNOME (traducciones + locales es_*). start.sh lo usa si el teléfono está en español.
apt-get install -y --no-install-recommends locales language-pack-es language-pack-gnome-es
touch /root/.extras-2-done
echo '>> sudo, Firefox y español listos'
