#!/bin/bash
# Corre bench.sh a través de la app (debug) con los extras de am dados, y muestra la tabla.
# Uso: bash app-bench.sh "<extras de am>" [N] [ER]      p. ej.: bash app-bench.sh "--es pin off" 3 '^(stat|tar)$'
# Copia primero bench.sh a la app y exige la app instalada en modo debug.
export MSYS_NO_PATHCONV=1
A=${ADB:-/e/Desarrollo/android-sdk/platform-tools/adb.exe}
EXTRAS=$1; N=${2:-3}; SOLO=${3:-.}
$A push "$(dirname "$0")/bench.sh" /data/local/tmp/bench.sh >/dev/null
$A shell "run-as com.coddily.ubuntu sh -c 'cp /data/local/tmp/bench.sh files/rootfs/root/bench.sh; : > files/setup.log'"
$A shell am force-stop com.coddily.ubuntu
$A shell "am start --activity-single-top -n com.coddily.ubuntu/.MainActivity --es flavor Xfce $EXTRAS --es sh 'bash /root/bench.sh $N \"$SOLO\"'" >/dev/null
for i in $(seq 1 100); do
  sleep 6
  $A shell "run-as com.coddily.ubuntu grep -c '# fin$' files/setup.log" | tr -d '\r' | grep -qx 1 && break
done
$A shell "run-as com.coddily.ubuntu grep -E 'ms   \(' files/setup.log" | sed 's/^[^ ]* //; s/   (.*//'
$A shell am force-stop com.coddily.ubuntu
