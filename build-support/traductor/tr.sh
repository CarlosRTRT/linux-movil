# Prueba del traductor desde la app: sh files/tr.sh <programa> <argv0> [args...]
L=$(dirname $(pm path com.coddily.ubuntu | cut -d: -f2))/lib/arm64
R=${RAIZ:-/data/user/0/com.coddily.ubuntu/files/rootfs}
cd $R/root
unset LD_LIBRARY_PATH LD_PRELOAD BOOTCLASSPATH DEX2OATBOOTCLASSPATH SYSTEMSERVERCLASSPATH
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin HOME=/root LANG=C.UTF-8 TERM=xterm-256color SHELL=/bin/bash PWD=/root
exec $L/libtraductor.so 1 $R "$@" 2>&1
