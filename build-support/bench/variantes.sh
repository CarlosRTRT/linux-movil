#!/bin/bash
# Compara variantes de PRoot con bench.sh, corriendo desde la app (ver pb.sh).
# Uso: bash variantes.sh "<ER pruebas>" "nombre|PFLAGS|PENV|NOPROC" ...   (campos vacíos = por defecto)
# Los .sh se copian a la app; la app debe estar instalada en modo debug.
export MSYS_NO_PATHCONV=1
A=${ADB:-/e/Desarrollo/android-sdk/platform-tools/adb.exe}
H=$(dirname "$0"); SOLO=$1; shift
$A push $H/pb.sh /data/local/tmp/pb.sh >/dev/null; $A push $H/bench.sh /data/local/tmp/bench.sh >/dev/null
# el filtro va en un archivo: pasarlo entrecomillado por adb + am + sh + bash es una trampa
printf 'bash /root/bench.sh 3 "%s"\n' "$SOLO" > "$TEMP/run.sh"; $A push "$TEMP/run.sh" /data/local/tmp/run.sh >/dev/null
$A shell "run-as com.coddily.ubuntu sh -c 'cp /data/local/tmp/pb.sh files/pb.sh; cp /data/local/tmp/bench.sh files/rootfs/root/bench.sh; cp /data/local/tmp/run.sh files/rootfs/root/run.sh'"
for v in "$@"; do
  IFS='|' read -r nombre pflags penv noproc <<<"$v"
  { [ -n "$pflags" ] && echo "PFLAGS='$pflags'"; [ -n "$penv" ] && echo "PENV='$penv'"; [ -n "$noproc" ] && echo "NOPROC=1"; echo :; } > "$TEMP/pb.env"
  $A push "$TEMP/pb.env" /data/local/tmp/pb.env >/dev/null
  $A shell "run-as com.coddily.ubuntu sh -c 'cp /data/local/tmp/pb.env files/pb.env; : > files/setup.log'"
  $A shell am force-stop com.coddily.ubuntu
  $A shell "am start --activity-single-top -n com.coddily.ubuntu/.MainActivity --es host 'sh /data/data/com.coddily.ubuntu/files/pb.sh \"bash /root/run.sh\"'" >/dev/null
  # termina con «# fin» o, si el comando falla, con «[host exit»
  for i in $(seq 1 100); do
    sleep 5
    $A shell "run-as com.coddily.ubuntu grep -cE '# fin\$|\\[host exit' files/setup.log" | tr -d '\r' | grep -qx '[1-9]' && break
  done
  echo "== $nombre"; $A shell "run-as com.coddily.ubuntu grep -E 'ms   \(|exit [1-9]|rror' files/setup.log" | sed 's/^[^ ]* //; s/   (.*//'
done
$A shell "run-as com.coddily.ubuntu rm -f files/pb.env"; $A shell am force-stop com.coddily.ubuntu
