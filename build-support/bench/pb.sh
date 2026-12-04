#!/system/bin/sh
# Lanza un comando dentro de Ubuntu con PRoot como lo hace la app, pero con opciones variables, para medir.
# Se ejecuta DESDE la app (gancho de depuración `--es host`), no desde adb shell: un proceso lanzado por adb
# corre en otro grupo de prioridad y da medidas engañosas.
# Config en files/pb.env (se lee con `.`): PFLAGS, PENV, NOPROC=1 (sin montajes _proc_*), SISTEMA.
# Uso: sh pb.sh '<comando bash dentro del sistema>'
L=$(dirname $(pm path com.coddily.ubuntu | cut -d: -f2))/lib/arm64
D=/data/data/com.coddily.ubuntu/files
PFLAGS="-0 --link2symlink --kill-on-exit --sysvipc -L"; SISTEMA=rootfs
[ -f $D/pb.env ] && . $D/pb.env
export LD_LIBRARY_PATH=$L:$D/lib PROOT_LOADER=$L/libproot-loader.so PROOT_TMP_DIR=$D/tmp
[ -n "$PENV" ] && export $PENV
B=""; [ -z "$NOPROC" ] && for f in $D/sysdata/_proc_*; do [ -f "$f" ] && B="$B -b $f:$(basename $f | tr _ /)"; done
exec $L/libproot.so -r $D/$SISTEMA $PFLAGS -b /dev -b /proc -b /sys -b /dev/urandom:/dev/random -b $D/shm:/dev/shm \
  -b $D/sysdata/empty:/sys/fs/selinux -b $D/sysdata/cpuinfo:/proc/cpuinfo $B \
  -w /root /usr/bin/env -i HOME=/root PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin LANG=C.UTF-8 \
  /bin/bash -c "$1" 2>&1
