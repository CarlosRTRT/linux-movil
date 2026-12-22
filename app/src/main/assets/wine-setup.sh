set -e
# Programas de Windows (opcional): Wine para ARM con Box64 (32 bits) y FEX (64 bits), del proyecto Hangover, y DXVK
# (Direct3D 8 a 11 sobre Vulkan). El de Hangover (2.7.1) dibuja mal en nuestro Turnip: se usa el oficial.
# «wine-setup.sh quitar» lo desinstala sin tocar los programas del usuario (~/.wine).
export DEBIAN_FRONTEND=noninteractive
if [ "$1" = quitar ]; then
  echo '>> Quitando Wine (tus programas de Windows se conservan)'
  apt-get purge -y 'hangover-*'
  rm -rf /opt/dxvk /usr/local/bin/wine /usr/local/share/applications/wine.desktop /root/.wine-1-done
  update-desktop-database /usr/local/share/applications 2>/dev/null || true
  exit 0
fi
T=/var/tmp/wine-setup; rm -rf $T; mkdir -p $T; trap 'rm -rf $T' EXIT; cd $T
baja() { curl -#fL --retry 5 -C - -o "$1" "$2"; echo "$3  $1" | sha256sum -c -; }
echo '>> Descargando Wine (unos 310 MB)'
baja wine.tar https://github.com/AndreRH/hangover/releases/download/hangover-12.0-rc3/hangover_12.0-rc3_ubuntu2404_noble_arm64.tar e174d6493796dd1a79b2e373700176a3c1a8ee43d0dfaf2e40a1786bda493911
baja dxvk.tgz https://github.com/doitsujin/dxvk/releases/download/v3.2.1/dxvk-3.2.1.tar.gz 18798917339c189a6b310f7f72a52fb85bbffc3b2c947b7934b5d271e522405c
tar -xf wine.tar --wildcards '*.deb'; rm wine.tar
echo '>> Instalando Wine (tarda unos minutos)'
apt-get update
apt-get install -y --no-install-recommends python3 desktop-file-utils ./*.deb
mkdir -p /opt/dxvk; tar --no-same-owner --strip-components=1 -xzf dxvk.tgz -C /opt/dxvk
echo '>> Recortando Wine'
# Dos tercios de Wine son información de depuración, en las últimas secciones de cada .dll y .exe (las de nombre
# «/n»). Se quitan aquí, y así tampoco se copian a ~/.wine: 4,6 GB menos 2,9.
python3 - /usr/lib/wine <<'P'
import os, struct, sys
quitado = 0
for carpeta, _, archivos in os.walk(sys.argv[1]):
    for a in archivos:
        with open(os.path.join(carpeta, a), 'r+b') as f:
            b = f.read(4096)
            if b[:2] != b'MZ': continue
            pe, = struct.unpack_from('<I', b, 60)
            n, = struct.unpack_from('<H', b, pe + 6)
            tabla = pe + 24 + struct.unpack_from('<H', b, pe + 20)[0]
            alinea, = struct.unpack_from('<I', b, pe + 56)
            sec = [(b[o:o + 1], *struct.unpack_from('<IIII', b, o + 8)) for o in range(tabla, tabla + 40 * n, 40)]
            depura = [s[0] == b'/' for s in sec]
            if True not in depura: continue
            i = depura.index(True)
            if i == 0 or not all(depura[i:]) or not sec[i][4]: continue # orden inesperado: se deja como está
            corte, tam = sec[i][4], f.seek(0, 2)
            if any(s[3] and s[4] + s[3] > corte for s in sec[:i]): continue
            fin = sec[i - 1][2] + max(sec[i - 1][1], sec[i - 1][3])
            f.seek(pe + 6); f.write(struct.pack('<H', i))
            f.seek(pe + 12); f.write(bytes(8)) # tabla de símbolos: estaba en lo quitado
            f.seek(pe + 80); f.write(struct.pack('<I', -(-fin // alinea) * alinea)) # SizeOfImage
            f.seek(tabla + 40 * i); f.write(bytes(40 * (n - i)))
            f.truncate(corte); quitado += tam - corte
print(f'>> {quitado >> 20} MB menos')
P
install -Dm755 /root/wine-lanzador.sh /usr/local/bin/wine
mkdir -p /usr/local/share/applications
# Abrir .exe, .msi y accesos directos con doble toque (el del paquete no reconoce el tipo que da Ubuntu 24.04 a los .exe)
cat > /usr/local/share/applications/wine.desktop <<'D'
[Desktop Entry]
Type=Application
Name=Programa de Windows (Wine)
Exec=/usr/local/bin/wine start /unix %f
MimeType=application/x-ms-dos-executable;application/x-msdownload;application/vnd.microsoft.portable-executable;application/x-msi;application/x-ms-shortcut;application/x-bat;
Icon=wine
NoDisplay=true
StartupNotify=true
D
update-desktop-database /usr/local/share/applications
touch /root/.wine-1-done
echo '>> Wine listo: abre un .exe desde Archivos'
