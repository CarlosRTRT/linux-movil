set -e
export DEBIAN_FRONTEND=noninteractive
# Sin systemd: que los paquetes no intenten arrancar servicios
printf '#!/bin/sh\nexit 101\n' > /usr/sbin/policy-rc.d; chmod +x /usr/sbin/policy-rc.d
# proot no puede cambiar de usuario para el sandbox de apt
echo 'APT::Sandbox::User "root";' > /etc/apt/apt.conf.d/99proot
echo '>> Actualizando lista de paquetes'
apt-get update
echo '>> Instalando el escritorio de Kali'
# El escritorio XFCE de Kali (tema, menús de herramientas) sin todos sus recomendados: las herramientas
# se instalan luego según lo que se necesite (p. ej. sudo apt install kali-linux-default)
apt-get install -y --no-install-recommends \
  kali-desktop-xfce xfce4-terminal dbus-x11 fonts-dejavu-core \
  tigervnc-standalone-server tigervnc-tools novnc websockify
touch /root/.setup-kali-done
echo '>> Escritorio de Kali instalado'
