#!/bin/bash
# Benchmark de rendimiento DENTRO del sistema (PRoot). Mide lo que PRoot encarece: llamadas al sistema,
# archivos y procesos. Cada prueba se repite N veces y se da la mediana en milisegundos (menos es mejor).
# Uso: bash bench.sh [N] [ER]   (N = repeticiones, por defecto 3; ER = solo las pruebas cuyo nombre case)
N=${1:-3}; SOLO=${2:-.}
now() { date +%s%N; }

mediana() { printf '%s\n' "$@" | sort -n | awk '{a[NR]=$1} END {print a[int((NR+1)/2)]}'; }

# prueba <nombre> <comando bash>
prueba() {
  local nombre=$1 cmd=$2 r=() i s e
  [[ $nombre =~ $SOLO ]] || return
  for ((i = 0; i < N; i++)); do
    s=$(now); bash -c "$cmd" >/dev/null 2>&1; e=$(now)
    r+=($(( (e - s) / 1000000 )))
  done
  printf '%-14s %7s ms   (%s)\n' "$nombre" "$(mediana "${r[@]}")" "${r[*]}"
}

B=/tmp/bench.$$; mkdir -p $B
echo "# $(date '+%F %T')  N=$N  $(uname -r)"

prueba stat    'find /usr/lib -type f -size +0 | wc -l'
prueba leer    'tar cf - /usr/share/doc 2>/dev/null | wc -c'
prueba crear   "mkdir -p $B/c; for i in \$(seq 1500); do echo x > $B/c/f\$i; done; rm -rf $B/c"
prueba procesos 'for i in $(seq 200); do /bin/true; done'
prueba tar     "tar cf $B/d.tar /usr/share/doc 2>/dev/null; mkdir -p $B/x; tar xf $B/d.tar -C $B/x; rm -rf $B/x $B/d.tar"
prueba dpkg    'dpkg -S /usr/bin/true /bin/ls /usr/bin/env; dpkg -l | wc -l'
prueba apt     'apt-cache stats; apt-cache policy bash coreutils'
if command -v python3 >/dev/null; then
  prueba py-inicio 'for i in $(seq 15); do python3 -c pass; done'
  prueba py-stat   "python3 -c \"import os
for i in range(20000): os.stat('/usr/bin/env')\""
fi
rm -rf $B
echo "# fin"
