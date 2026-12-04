#!/system/bin/sh
# Compara el mismo find con y sin PRoot. Se ejecuta DESDE la app (gancho `--es host`): sh files/rapido.sh
# Sin PRoot: cargador glibc parcheado de nativeLibraryDir (libglibc-ld.so) + libc parcheada en files/fastlib.
D=/data/data/com.coddily.ubuntu/files; R=$D/rootfs
LD=$(dirname $(pm path com.coddily.ubuntu | cut -d: -f2))/lib/arm64/libglibc-ld.so
LP="--library-path $D/fastlib:$R/usr/lib/aarch64-linux-gnu:$R/lib/aarch64-linux-gnu"
mkdir -p $D/lib; ln -sf $(dirname $LD)/libtalloc.so $D/lib/libtalloc.so.2 # la ruta de la app cambia en cada instalación
ms() { echo $(( ($(date +%s%N) - $1) / 1000000 )); }
for i in 1 2 3; do
  s=$(date +%s%N); n=$($LD $LP $R/usr/bin/find $R/usr/lib -type f -size +0 | wc -l); echo "sin proot: $n archivos, $(ms $s) ms"
done
for i in 1 2 3; do
  s=$(date +%s%N); n=$(sh $D/pb.sh 'find /usr/lib -type f -size +0 | wc -l'); echo "con proot: $n archivos, $(ms $s) ms"
done
for i in 1 2 3; do
  s=$(date +%s%N); n=$($LD $LP $R/usr/bin/tar cf - $R/usr/share/doc 2>/dev/null | wc -c); echo "sin proot tar: $n bytes, $(ms $s) ms"
done
for i in 1 2 3; do
  s=$(date +%s%N); n=$(sh $D/pb.sh 'tar cf - /usr/share/doc 2>/dev/null | wc -c'); echo "con proot tar: $n bytes, $(ms $s) ms"
done
