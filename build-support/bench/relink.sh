# Convierte los enlaces simbólicos absolutos del sistema en relativos (mismo destino). Guarda la lista para revertir.
# Excluye destinos en /proc, /dev y /sys (vienen del sistema real) y no entra en esos directorios.
LISTA=/root/.enlaces-absolutos.txt
find / \( -path /proc -o -path /sys -o -path /dev -o -path /tmp -o -path /data \) -prune -o -type l -lname '/*' -print 2>/dev/null > /tmp/enl.txt
echo "absolutos encontrados: $(wc -l < /tmp/enl.txt)"
n=0
while IFS= read -r l; do
  t=$(readlink "$l")
  case "$t" in /proc/*|/dev/*|/sys/*|/proc|/dev|/sys) continue;; esac
  r=$(realpath -m -s --relative-to="$(dirname "$l")" "$t")
  printf '%s\t%s\n' "$l" "$t" >> $LISTA
  ln -sfn "$r" "$l" && n=$((n+1))
done < /tmp/enl.txt
echo "convertidos: $n  (lista en $LISTA)"
echo "cc -> $(readlink /usr/bin/cc); alternatives/cc -> $(readlink /etc/alternatives/cc); gcc ok: $(test -x /usr/bin/cc && echo si)"
rm -f /tmp/enl.txt
