set -e
export DEBIAN_FRONTEND=noninteractive
printf '#!/bin/sh\nexit 101\n' > /usr/sbin/policy-rc.d; chmod +x /usr/sbin/policy-rc.d
echo 'APT::Sandbox::User "root";' > /etc/apt/apt.conf.d/99proot
echo '>> Actualizando lista de paquetes'
apt-get update
echo '>> Instalando Ubuntu GNOME (el escritorio original)'
# Sin recomendados: snapd/firefox (snap) no funcionan sin systemd. Yaru y fondos sí, son el aspecto de Ubuntu.
apt-get install -y --no-install-recommends \
  ubuntu-desktop-minimal yaru-theme-gnome-shell yaru-theme-gtk yaru-theme-icon \
  ubuntu-wallpapers fonts-ubuntu dbus-x11 gnome-terminal gnome-text-editor \
  tigervnc-standalone-server tigervnc-tools novnc websockify
# Sin logind en proot: si GNOME lo encuentra por dbus, espera una sesión que nunca llega
find /usr/share/dbus-1 -iname '*login1*' -delete
touch /root/.setup-gnome-done
echo '>> Ubuntu GNOME instalado'
