p() { printf '%-34s' "$1"; shift; if "$@" >/dev/null 2>&1; then echo ok; else echo "FALLA rc=$?"; fi; }
p "ls /usr/lib"            ls /usr/lib
p "stat archivo"           stat /usr/lib/os-release
p "test -e"                test -e /usr/lib/os-release
p "cat archivo"            cat /usr/lib/os-release
p "find -maxdepth 1"       find /usr/lib -maxdepth 1
p "find -maxdepth 2"       find /usr/lib -maxdepth 2
p "find -type f -size +0"  find /usr/share/doc -type f -size +0
p "ls -R"                  ls -R /usr/share/doc
p "ls -la"                 ls -la /usr/bin/cc /etc
p "tar cf"                 tar cf /tmp/x.tar /usr/share/doc/bash
p "cp -r"                  cp -r /usr/share/doc/bash /tmp/bashdoc
p "rm -rf"                 rm -rf /tmp/bashdoc /tmp/x.tar
p "dpkg -S"                dpkg -S /usr/bin/true
p "apt-cache policy"       apt-cache policy bash
p "python3 -c"             python3 -c "import os; os.stat('/usr/bin/env')"
p "perl"                   perl -e 'print 1'
s=$(date +%s%N); for i in $(seq 200); do /bin/true; done; echo "200 procesos: $(( ($(date +%s%N) - s) / 1000000 )) ms"
s=$(date +%s%N); ls -R /usr/share/doc | wc -l; echo "ls -R doc: $(( ($(date +%s%N) - s) / 1000000 )) ms"
