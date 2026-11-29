set -e
export DEBIAN_FRONTEND=noninteractive
# Sin systemd: que los paquetes no intenten arrancar servicios
printf '#!/bin/sh\nexit 101\n' > /usr/sbin/policy-rc.d; chmod +x /usr/sbin/policy-rc.d
# proot no puede cambiar de usuario para el sandbox de apt
echo 'APT::Sandbox::User "root";' > /etc/apt/apt.conf.d/99proot
echo '>> Actualizando lista de paquetes'
apt-get update
echo '>> Instalando escritorio'
apt-get install -y --no-install-recommends \
  xfce4 xfce4-terminal dbus-x11 fonts-dejavu-core \
  tigervnc-standalone-server tigervnc-tools novnc websockify
touch /root/.setup-done
echo '>> Escritorio instalado'
