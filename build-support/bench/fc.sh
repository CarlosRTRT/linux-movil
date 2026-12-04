#!/system/bin/sh
# Experimento: Ubuntu sin PRoot = cargador glibc parcheado + libc parcheada + fakechroot (LD_PRELOAD) + fdat.so.
# Se ejecuta DESDE la app (gancho `--es host`): sh files/fc.sh '<comando bash dentro del sistema>'
D=/data/data/com.coddily.ubuntu/files; R=$D/rootfs
LD=$(dirname $(pm path com.coddily.ubuntu | cut -d: -f2))/lib/arm64/libglibc-ld.so
mkdir -p $D/shm # antes de exportar LD_LIBRARY_PATH: mkdir es de Android
LIBS=$D/fastlib:$R/usr/lib/aarch64-linux-gnu:$R/lib/aarch64-linux-gnu
# Carpetas privadas que los binarios piden por RUNPATH absoluto: el cargador las busca sin traducir (en la raíz
# de Android). Al final, para no tapar las del sistema. Lista sacada con readelf -d (ver docs/sin-proot.md).
for d in usr/lib/aarch64-linux-gnu/pulseaudio usr/lib/aarch64-linux-gnu/gvfs usr/lib/aarch64-linux-gnu/systemd \
         usr/lib/aarch64-linux-gnu/pipewire-0.3 usr/lib/aarch64-linux-gnu/samba usr/lib/aarch64-linux-gnu/libproxy \
         usr/lib/aarch64-linux-gnu/mutter-14 usr/lib/gnome-shell usr/lib/gnome-settings-daemon-46 usr/libexec/sudo \
         usr/lib/man-db usr/lib/aarch64-linux-gnu/tracker-3.0 usr/lib/aarch64-linux-gnu/tracker-miners-3.0 \
         usr/lib/aarch64-linux-gnu/libunity; do
  [ -d $R/$d ] && LIBS=$LIBS:$R/$d
done
export FAKECHROOT=true FAKECHROOT_BASE=$R FAKECHROOT_ELFLOADER=$LD FAKECHROOT_LDLIBPATH=$LIBS
# /dev, /proc y /sys son los reales; /data, /system y /apex, rutas de Android (sin /data se rompe cp -r)
export FAKECHROOT_EXCLUDE_PATH=/dev:/proc:/sys:/data:/system:/apex
export LD_LIBRARY_PATH=$LIBS LD_PRELOAD=$D/fastlib/fdat.so:$R/usr/lib/aarch64-linux-gnu/fakechroot/libfakechroot.so
export PATH=/usr/local/bin:/usr/bin:/bin HOME=/root LANG=C.UTF-8 SHELL=/bin/bash
# glibc abre sus archivos de idioma y de conversión con llamadas internas que fakechroot no ve: rutas reales.
# Con LOCPATH, glibc no lee locale-archive: cada idioma debe existir como carpeta (localedef ... /usr/lib/locale/xx.utf8)
export LOCPATH=$R/usr/lib/locale GCONV_PATH=$R/usr/lib/aarch64-linux-gnu/gconv FDAT_SHM=$D/shm
cd $R/root && exec $LD --library-path $LIBS $R/usr/bin/bash -c "$1" 2>&1
