# Prueba del traductor con enlaces de PRoot --link2symlink (los enlaces duros de apt), con la forma que dejaba
# perl roto: X -> ../../data/data/<app>/files/rootfs/<dir>/.l2s.X0001 -> ...0002. Uso: sh files/tr.sh /bin/bash bash /root/prueba-l2s.sh
set -e
R=../../data/data/com.coddily.ubuntu/files/rootfs/root/l2s
rm -rf /root/l2s; mkdir -p /root/l2s; cd /root/l2s
echo hola-l2s > .l2s.q0001.0002; cp /bin/true .l2s.t0001.0002
ln -s $R/.l2s.q0001.0002 .l2s.q0001; ln -s $R/.l2s.q0001 q
ln -s $R/.l2s.t0001.0002 .l2s.t0001; ln -s $R/.l2s.t0001 t
printf '#!/root/l2s/t\n' > guion; chmod +x guion
test "$(cat /root/l2s/q)" = hola-l2s; test "$(cat q)" = hola-l2s   # leer, por ruta absoluta y relativa
/root/l2s/t; ./guion                                                 # ejecutar, y como intérprete de un guion
rm -rf /root/l2s; echo "prueba-l2s: ok"
