# Ubuntu sin PRoot en Android (experimento)

> Estado: **experimental**, integrado en la app como «Modo rápido» (Ubuntu XFCE, Ubuntu GNOME y Kali). Medido en un Samsung S23
> Ultra (Snapdragon 8 Gen 2, Android 17, kernel 5.15), con Ubuntu 24.04 arm64.

Ubuntu Móvil ejecuta Ubuntu con [PRoot](https://proot-me.github.io/). PRoot simula el `chroot` vigilando cada
llamada al sistema con `ptrace` y traduciendo las rutas. Funciona sin root, pero cada llamada que toca una
ruta cuesta dos cambios de contexto. Por eso, en el mismo teléfono, recorrer 10 000 archivos tarda entre 1 y 3 s
con PRoot y unos 0,15 s fuera de él.

Este documento describe cómo ejecutar los programas de Ubuntu **sin `ptrace`**: con el cargador de glibc
lanzado desde la carpeta de librerías de la app y la traducción de rutas hecha dentro de cada proceso. Ninguna
pieza requiere root.

## Resultados

| tarea | con PRoot | sin PRoot | mejora |
|---|---|---|---|
| `git init` + `add` + `commit` (204 archivos) | 545 ms | 79-95 ms | ~6x |
| `git status` | 43 ms | 8-10 ms | ~5x |
| compilar un «hola mundo» con `gcc` | 259 ms | 51 ms | ~5x |
| `make -j8`, 61 archivos C | 1 115 ms | 460 ms | 2,4x |
| `make -j1`, 61 archivos C | 5 253 ms | 1 383 ms | 3,8x |
| lanzar 200 procesos (`/bin/true`) | ~1 500 ms | ~290 ms | ~5x |
| arrancar Python ×5 | 270 ms | 96 ms | 2,8x |
| arrancar `node` ×5 | 616 ms | 411 ms | 1,5x |
| arrancar Firefox (hasta ver la ventana) | ~2 550 ms | ~1 220 ms | ~2x |
| arrancar el escritorio XFCE (hasta ver el escritorio) | ~1 370 ms | ~600 ms | ~2,3x |
| `find` de ~10 500 archivos | 1-3 s | 50-77 ms | ~20x |

Comandos comprobados: `ls`, `ls -la`, `stat`, `cat`, `find`, `ls -R`, `tar` (rutas absolutas y relativas), `cp -r`,
`rm -rf`, `dpkg -S`, `apt-cache`, `python3`, `perl`, `git`, `gcc`, `make`, `node`, `xfce4-terminal`, Firefox y la sesión XFCE completa.

## Cómo medir sin engañarse

**Mide desde el proceso de la app, no desde `adb shell`.** Un proceso lanzado con `adb shell run-as` corre en
un grupo de prioridad bajo y Android lo manda a los núcleos lentos. Así medí al principio una mejora de
5-7x al fijar PRoot a ciertos núcleos con `taskset`. Desde la app, en primer plano, esa mejora desaparecía
por completo. Los scripts de `build-support/bench/` usan el gancho de depuración de la app (`--es host` /
`--es sh`) por esta razón.

Ideas que medí y **no** mejoran nada (dentro de la app):

| idea | resultado |
|---|---|
| fijar PRoot a núcleos (`taskset`) | igual (en el kernel probado los núcleos 6 y 7 no se pueden fijar solos) |
| PRoot sin `--sysvipc` | igual |
| PRoot sin los montajes `_proc_*` | igual |
| PRoot sin seccomp (`PROOT_NO_SECCOMP=1`) | **35-60% peor**: el atajo seccomp de PRoot ya está activo |
| *user namespaces* (`unshare -U`) | bloqueados: `EINVAL` (`unshare -m`: `EPERM`) |
| `SCHED_FIFO` / `SCHED_RR` | requieren `CAP_SYS_NICE`; una app no lo tiene |

## Las restricciones de Android y cómo se sortean

### 1. No se puede ejecutar nada de la carpeta de datos

Desde Android 10, una app no puede ejecutar (`execve`) archivos de su carpeta de datos (SELinux,
`untrusted_app`). Ejecutar `rootfs/usr/bin/true` da `Permission denied`.

Pero sí se permiten dos cosas:

- Ejecutar archivos de `nativeLibraryDir` (las librerías nativas del APK), que es lo que ya hace PRoot.
- Mapear con permiso de ejecución (`mmap PROT_EXEC`) archivos de la carpeta de datos.

Así que se empaqueta **el cargador de glibc de Ubuntu** (`ld-linux-aarch64.so.1`) en el APK como
`libglibc-ld.so` y se le pasa el programa como argumento:

```sh
$NATIVE/libglibc-ld.so --library-path $R/usr/lib/aarch64-linux-gnu $R/usr/bin/ls /
```

El cargador mapea el programa y sus librerías por su cuenta; el kernel nunca hace `execve` de un archivo de
datos.

### 2. El filtro seccomp de las apps mata tres llamadas que glibc hace al arrancar

Con eso, `true`, `ls` y `bash` mueren al instante con `Bad system call` (SIGSYS). Para saber qué llamada
lo causa, `syscalls.c` las prueba una a una en procesos hijos. Resultado: el filtro de las apps **mata**

| llamada | número (arm64) |
|---|---|
| `rseq` | 293 |
| `set_robust_list` | 99 |
| `get_robust_list` | 100 |

y deja pasar todo lo demás que se probó (incluidas `clone3`, `statx`, `faccessat2`, `memfd_create` y
`openat2`). glibc llama a `set_robust_list` al iniciar cada hilo y **no se puede desactivar**
(`GLIBC_TUNABLES=glibc.pthread.rseq=0` solo apaga `rseq`). PRoot no sufre esto porque cancela esas
llamadas en su parada de `ptrace`, que el kernel atiende antes que el filtro seccomp.

glibc tolera que esas tres llamadas fallen. `parchear-glibc.ps1` busca en `ld.so` y `libc.so.6` cada
`svc #0` precedido (a no más de 16 instrucciones) de `mov x8, #<número>` y lo sustituye por
`movn x0, #37` (`x0 = -38 = -ENOSYS`). Se parchea una **copia**; el sistema instalado no se toca:

- `libc.so.6`: `rseq` ×1, `set_robust_list` ×2.
- `ld.so`: `rseq` ×1, `set_robust_list` ×1. Aquí el `mov` está a 7-12 instrucciones del `svc`; con una
  ventana de 6 no se encontraba.

### 3. Traducir las rutas dentro del proceso: fakechroot + `fdat.so`

Con el cargador y glibc parcheados, los programas arrancan, pero ven las rutas de Android: `/etc` es el de
Android y no el de Ubuntu, y los subprocesos vuelven a chocar con la prohibición de `execve`.
[fakechroot](https://github.com/dex4er/fakechroot) resuelve las dos cosas desde `LD_PRELOAD`: traduce las
rutas en las funciones de `libc` y convierte cada `execve` en una ejecución del cargador
(`FAKECHROOT_ELFLOADER`).

Con fakechroot solo, fallaban `find`, `tar` y `rm -rf`. `fdat.c` es un módulo propio (~100 líneas de C, sin
cabeceras, compilado con el clang del NDK) que se carga **antes** que fakechroot y corrige cuatro problemas:

| problema | causa | arreglo en `fdat.so` |
|---|---|---|
| `find`, `rm -rf`, `cp -r` dan ENOENT | fakechroot vuelve a traducir llamadas `*at` con un descriptor de directorio **real** y un nombre relativo | si `dirfd != AT_FDCWD` y la ruta es relativa, llamada directa al kernel; con ruta absoluta, se reenvía con `AT_FDCWD` |
| `tar /ruta/absoluta` abre el `/etc` de Android | gnulib llama a `openat2` con `syscall()`; no hay función de glibc que interceptar | interceptar `syscall()` y devolver `ENOSYS` para `openat2` (437): gnulib vuelve a `openat`, que sí se traduce |
| `make` muere con SIGSYS | `POSIX_SPAWN_RESETIDS` hace que el hijo llame a `setresgid`, y el filtro seccomp lo mata | quitar esa opción en una copia de los atributos (los ID reales y efectivos ya son iguales) |
| `clear` (ncurses) muere con SIGSYS | llama a `setfsuid` | funciones de credenciales falsas (ver abajo) |
| `ls -l` aborta («buffer overflow detected») en enlaces simbólicos | las versiones fortificadas `__readlink_chk` / `__readlinkat_chk` de fakechroot fallan sin llegar al kernel (pasa igual sin `fdat.so`) | reimplementarlas con la misma comprobación que glibc y llamar al `readlink` normal |
| Firefox no encuentra sus archivos («Exec failed») | `/proc/self/exe` apunta al **cargador**, no al programa | `readlink("/proc/self/exe")` devuelve el programa: el primer argumento de `/proc/self/cmdline` tras las opciones del cargador, resuelto con `realpath` (como hace el kernel) |
| Firefox se cae (SIGSEGV) al crear su memoria compartida | `shm_open` abre `/dev/shm/…` con una llamada interna de glibc; Android no tiene `/dev/shm` | `shm_open`/`shm_unlink` (y `open`/`openat`/`unlink` sobre `/dev/shm/…`) usan `$FDAT_SHM`, la misma carpeta que PRoot monta ahí |
| «Locale not supported by C library» | glibc abre sus archivos de idioma y de conversión con llamadas internas | `LOCPATH` y `GCONV_PATH` con las rutas reales, en `fc.sh`. Con `LOCPATH`, glibc **no** lee `locale-archive`: cada idioma debe existir como carpeta (`localedef -i es_US -f UTF-8 /usr/lib/locale/es_US.utf8`, hecho con PRoot) |
| la sesión XFCE muere con SIGSYS | el filtro mata `accept` (202) pero deja `accept4` (242); glibc en arm64 usa `accept` (el servidor ICE de `xfce4-session`) | `accept` → `accept4(…, 0)` |
| el escritorio tarda 32 s en vez de 1,4 s | Android prohíbe los enlaces duros (`link` → EACCES). `iceauth` bloquea y guarda su archivo con `link`; sin autenticación ICE, los programas no se registran en `xfce4-session` y este espera a que venza el plazo de cada grupo | si `link`/`linkat` fallan con EACCES/EPERM, **copiar** creando el destino con `O_EXCL`: sigue siendo exclusivo (bloqueos) y el contenido sobrevive al borrar el original. Un enlace simbólico no sirve: `iceauth` borra el temporal y queda roto |
| complementos que no cargan (PulseAudio del panel, gvfs) | piden sus librerías privadas por `RUNPATH` **absoluto**, que el cargador resuelve sin traducir | añadir esas carpetas (sacadas con `readelf -d`) al final de la ruta de librerías de `fc.sh` |
| `node` muere con SIGSYS | libuv usa `io_uring` con `syscall()` | `syscall()` devuelve `ENOSYS` para `io_uring_*` (425-427) y libuv usa su alternativa |

#### Lo que mata el filtro seccomp de las apps

Además de `rseq`, `set_robust_list` y `get_robust_list` (apartado 2), una prueba con Python (`ctypes`, un hijo
por llamada) dio esta lista de llamadas que el filtro **mata** aunque no cambien nada:

| grupo | llamadas | en `fdat.so` |
|---|---|---|
| credenciales | `setuid`, `setgid`, `setreuid`, `setregid`, `setresgid`, `setfsuid`, `setfsgid`, `setgroups` (`setresuid` pasa) | si se pide el ID actual (o `-1`), éxito sin llamar al kernel; si se intenta cambiar, `EPERM` |
| `io_uring` | `io_uring_setup` | `ENOSYS` desde `syscall()` |
| claves | `keyctl`, `add_key` | `ENOSYS` desde `syscall()` |
| otras | `kcmp` | `ENOSYS` desde `syscall()` |
| sin cubrir | `syslog`, `acct`, `mount`, `chroot`, `fanotify_init`, `name_to_handle_at` | — |

Las funciones de credenciales falsas se interceptan por su nombre en glibc. Un programa que las llame con
`syscall(SYS_setuid, …)` seguiría muriendo.

### 4. Enlaces simbólicos absolutos

`make` no encontraba `cc`. El motivo: `/usr/bin/cc → /etc/alternatives/cc → /usr/bin/gcc` son enlaces
**absolutos**, y fakechroot traduce la ruta inicial, pero el kernel resuelve el destino del enlace contra la
raíz de Android. Es una limitación conocida de fakechroot.

`relink.sh` convierte los enlaces absolutos de Ubuntu en relativos, con el mismo destino. Con PRoot todo
sigue igual. Excluye los que apuntan a `/proc`, `/dev` y `/sys`, y guarda los destinos originales en
`/root/.enlaces-absolutos.txt` para poder revertirlo. En un Ubuntu 24.04 con escritorio convirtió 554 de 562.
`apt` y `update-alternatives` crean enlaces absolutos nuevos. En la app lo resuelve un *hook* de `dpkg`
(`DPkg::Post-Invoke`), que repasa las carpetas donde suelen aparecer después de cada instalación.

## Integración en la app: «Modo rápido (experimental)»

Un interruptor en la pantalla principal, para los tres escritorios (Ubuntu XFCE, Ubuntu GNOME y Kali). La primera versión integrada (0.1.4) usaba
fakechroot, `fdat.so` y una glibc parcheada; ahora el modo rápido usa **el traductor** (ver más abajo). Así no hace
falta preparar nada, ni instalar fakechroot, ni convertir enlaces, ni llevar glibc en el APK. Al arrancar el
escritorio con el modo activado:

1. **`start.sh`** (con PRoot) hace la configuración de siempre y, con su octavo argumento a `1`, en vez de lanzar
   XFCE guarda las variables de la sesión en `/tmp/sesion-rapida.env` y termina.
2. **`Rapido.preparar`** (Kotlin) añade el uid de la app a `/etc/passwd` y escribe `files/sudo-proot`, la orden de
   PRoot para el servidor de `sudo`.
3. **`Rapido.proceso`** lanza `sesion-rapida.sh` con `libtraductor.so`. Todo lo que arranque el escritorio corre a
   través del traductor: la terminal, Firefox y lo que se compile.

**`sudo` en el modo rápido.** Sin PRoot no hay root (ni `apt`). Tampoco se puede lanzar PRoot desde la sesión: es un
programa de Android, heredaría el filtro del traductor sin su manejador y moriría en la primera llamada atrapada. Así
que el traductor, antes de instalar su filtro, arranca un **servidor sin filtro** en `files/sudo.sock`.

`/usr/local/lib/ubuntu-movil/rapido/sudo`, que solo está en el `PATH` del modo rápido, es el traductor en modo
cliente. Envía al servidor sus descriptores 0, 1 y 2 (`SCM_RIGHTS`), el directorio y la orden. El servidor la
ejecuta con PRoot `-0` y los mismos montajes que la app, y devuelve el código de salida. Como la orden recibe la
misma terminal, `apt` muestra su progreso y hace sus preguntas.

**Comprobado en el teléfono:**
- El escritorio de Ubuntu y el de Kali arrancan en modo rápido, todos sus procesos con el traductor y ninguno con
  PRoot.
- `sudo id` devuelve root, respeta el directorio actual, y `sudo apt-get install` funciona.
- El modo normal no cambia.

**GNOME.** Necesita el bus D-Bus del sistema. Con PRoot, `start.sh` lo arranca dentro de PRoot; en modo rápido
moriría con PRoot al terminar el script. Así que en modo rápido:
- `start.sh` solo prepara su configuración y guarda también las variables de GNOME (`XDG_CURRENT_DESKTOP`,
  `LD_PRELOAD` de `gpu-select.so`…).
- `sesion-rapida.sh` arranca el bus y `gnome-session` a través del traductor, y sigue esperando a «GNOME Shell
  started» antes de decir READY.

GNOME Shell arranca unos 3 s después de lanzar la sesión, compone con la GPU y abre sus apps (`gnome-terminal` en
1,3 s).

## Cómo reproducirlo

Requiere la app en modo debug (gancho `--es host`) con `libglibc-ld.so` (el `ld.so` parcheado) en
`app/src/main/jniLibs/arm64-v8a/`.

1. Copiar `ld-linux-aarch64.so.1` y `libc.so.6` del rootfs y parchearlos:
   `powershell -File parchear-glibc.ps1 <entrada> <salida>`.
2. Poner el `ld.so` parcheado en `jniLibs` como `libglibc-ld.so` y recompilar. Copiar la `libc.so.6`
   parcheada y `fdat.so` a `files/fastlib/` de la app.
3. Dentro de Ubuntu (con PRoot): `apt-get install fakechroot` y `bash relink.sh`.
4. Lanzar desde la app: `sh files/fc.sh 'bash /root/fc-prueba.sh'` (la matriz de comandos).

`fc.sh` contiene todas las variables: `FAKECHROOT_BASE`, `FAKECHROOT_ELFLOADER`, `FAKECHROOT_LDLIBPATH`,
`FAKECHROOT_EXCLUDE_PATH=/dev:/proc:/sys:/data:/system:/apex` y
`LD_PRELOAD=fdat.so:libfakechroot.so`. Hay que excluir `/data` de la traducción: si no, se rompe `cp -r`.

## Experimento: atrapar llamadas al sistema sin `ptrace`

`fakechroot` traduce rutas dentro de las funciones de `libc`. Por eso no ve los programas en Go, los binarios
estáticos, las llamadas internas de glibc (idiomas, `RUNPATH`, `locale-archive`) ni las que se hacen con
`syscall()`. La idea es atrapar las llamadas **en el kernel**, pero dentro del propio proceso y sin `ptrace`.

**Syscall User Dispatch no está disponible.** `prctl(PR_SET_SYSCALL_USER_DISPATCH)` devuelve `EINVAL` en el kernel
5.15 del S23. No lo bloquea Android (eso habría dado SIGSYS): en arm64 la función llegó en versiones más nuevas del
kernel. Prueba: `build-support/bench/sud.c`.

**seccomp con `SECCOMP_RET_TRAP` sí funciona** (`build-support/bench/trap.c`, compilado con `gcc` dentro de Ubuntu y
ejecutado en modo rápido, con el filtro seccomp de la app):

1. **El filtro de Android usa `RET_TRAP`, no `RET_KILL`.** Con un manejador de SIGSYS instalado, `setgid` y
   `set_robust_list` no matan el proceso: el manejador recibe la señal (`si_code = SYS_SECCOMP`) y devuelve lo
   que quiera. Las llamadas bloqueadas se podrían emular sin parchear glibc. Eso sí, el manejador tiene que estar
   instalado antes de que arranque el cargador de glibc, que llama a `set_robust_list` antes que nada.
2. **Una app puede añadir su propio filtro** (`PR_SET_NO_NEW_PRIVS` y `seccomp(SECCOMP_SET_MODE_FILTER)`). El
   filtro puede mirar la dirección de la instrucción: atrapa una llamada salvo si sale de una «puerta» (un `svc`
   propio), y así el manejador la repite sin volver a atraparse. En arm64,
   `seccomp_data.instruction_pointer` es la dirección **siguiente** al `svc`. Con la del propio `svc`, la llamada
   repetida se atrapa sin fin y la pila se desborda.

| coste por llamada (bucle de 100 000) | |
|---|---|
| `getppid` directa | 234 ns |
| `getppid` atrapada con seccomp y repetida por la puerta | 1 009 ns |
| `stat` con PRoot | 113 000-132 000 ns |
| `stat` en el modo rápido actual (fakechroot) | 2 100-2 200 ns |

Atrapar cuesta unos 0,8 µs por llamada, el mismo orden que el modo rápido actual y unas 50 veces menos que PRoot.

**Diseño que sale de aquí (pendiente):** un lanzador propio en `nativeLibraryDir` haría cuatro cosas:

1. Instala el manejador de SIGSYS y el filtro: atrapar las llamadas con rutas, `execve` y las que bloquea Android.
2. Mapea él mismo el cargador del sistema y salta a él, sin `execve`, porque `execve` borra los manejadores y el
   filtro sigue activo.
3. El manejador traduce las rutas y repite la llamada por la puerta.
4. Un `execve` atrapado vuelve a pasar por el lanzador.

Con esto el traductor serviría para cualquier distribución con su propia glibc (incluida Kali) y para binarios
estáticos o en Go. También podría sustituir a fakechroot, a `fdat.so` y al parche de glibc. Es lo que hace la
plataforma *systrap* de gVisor. Lo difícil es la traducción completa de rutas (resolver enlaces simbólicos
componente a componente, como hace PRoot) y las señales: un programa que instale su propio manejador de SIGSYS
(Go lo hace) habría que interceptarlo en `rt_sigaction`.

## El traductor (fase 1)

`build-support/traductor/traductor.c` implementa ese diseño. Va como `libtraductor.so`, un binario estático de
~26 KB sin libc, enlazado en `0x66_0000_0000`. Se usa así:

```sh
libtraductor.so <1|0> <rootfs> <programa> <argv0> [args...]
```

El primer argumento es `1` la primera vez, para instalar el filtro, y `0` después, porque el filtro se hereda tras
un `execve`. Para probarlo hay un lanzador, `build-support/traductor/tr.sh`, que se ejecuta desde la app con el gancho
`--es host`.

**Ya funciona, sin PRoot, sin fakechroot y con la glibc de Ubuntu sin parchear:**

- `bash` y las 16 pruebas de la matriz: `find`, `tar`, `cp -r`, `rm -rf`, `ls -la`, `dpkg`, `apt-cache`, Python y
  Perl.
- `gcc`, incluido `gcc -static`.
- **Binarios estáticos**, también sus llamadas directas con `syscall()`. fakechroot ni siquiera puede lanzarlos.
- Apps gráficas sobre el servidor X de la app: `xfce4-terminal`, y `glxinfo` con la GPU (`FD740`, OpenGL 4.6).
- **Firefox**: ventana en ~1,4 s, con sus procesos de contenido.

**Rendimiento** (S23 Ultra, app en primer plano):

| | PRoot | traductor | fakechroot |
|---|---|---|---|
| `stat` | 88 µs | 2,7-3,2 µs | 2,4-2,5 µs |
| `fork` + `exec` de `/bin/true` | 2,11 ms | 1,07-1,13 ms | 1,12-1,13 ms |
| 200 procesos (`bash`) | 1 282 ms | 242 ms | 262 ms |
| `ls -R` de 5 700 entradas | 623 ms | 28 ms | 25 ms |

El traductor rinde como fakechroot y no tiene sus huecos: todo se atrapa en el kernel, y eso incluye las llamadas
internas de glibc, `RUNPATH`, `locale-archive` y `shm_open`. Si el teléfono está bloqueado, la app corre en segundo
plano y todo va unas 5 veces más lento; hay que medir con la app en primer plano.

**Lo que hubo que resolver:**

| problema | causa | arreglo |
|---|---|---|
| la llamada repetida por la «puerta» se atrapaba sin fin | en arm64, `seccomp_data.instruction_pointer` es la instrucción siguiente al `svc` | comparar con la dirección siguiente |
| `getcwd` devolvía la ruta de Android | `/data/user/0/<app>` y `/data/data/<app>` son la misma carpeta y el kernel usa la segunda | al arrancar, preguntar al kernel cómo nombra la raíz y quitar los dos prefijos |
| `execvp` moría con 127 | un `execve` a una ruta inexistente relanzaba el traductor en vez de devolver ENOENT | comprobar con `faccessat` antes de relanzar |
| Firefox no encontraba sus archivos | `/proc/self/exe` daba `/usr/bin/firefox`, que es un enlace | resolver la ruta componente a componente, siguiendo los enlaces con su texto de Ubuntu |
| Firefox: SIGSEGV | su pila alternativa de señales es de 16 KB y el manejador usaba unos 12 KB | `traduce` sin búferes intermedios; cada caso en su propia función, con solo los búferes que necesita |
| Firefox: SIGSYS mortal | el filtro dejaba pasar los 4 GB de `0x66_xxxx_xxxx` | dejar pasar solo el primer MB, donde está el traductor |
| hijos de `posix_spawn` muertos por SIGSYS | `clone3` con `CLONE_CLEAR_SIGHAND` quita el manejador en el hijo | `clone3` devuelve ENOSYS; glibc usa `clone` y reinicia los manejadores con `sigaction`, que se intercepta |
| un proceso de Firefox caído (señal 11) | los *sandbox* seccomp de sus procesos auxiliares quieren su propio manejador de SIGSYS | `MOZ_DISABLE_RDD_SANDBOX`, `…_UTILITY_…`, `…_SOCKET_PROCESS_…` y `…_GMP_SANDBOX` |
| VS Code (Electron) parecía abrir pero no mostraba nada | Chromium lanza sus procesos auxiliares con `execve("/proc/self/exe")`, y `/proc/self/exe` era el traductor: se cargaba a sí mismo con los argumentos equivocados, el proceso de GPU moría una y otra vez y Chromium abortaba | un `execve` de `/proc/self/exe` (o `/proc/<pid propio>/exe`) usa la ruta del programa |
| `ps`, `top`, `pkill -f` y la terminal de VS Code veían «libtraductor.so 0 <rootfs> …» | la configuración del traductor viajaba en los argumentos | tras un `execve` viaja en la variable `TRADUCTOR`, que se retira antes de arrancar el programa: la línea de órdenes es la del programa |
| aviso de Android «no compatible con 16 KB» (solo en builds de depuración) | el binario estaba enlazado con páginas de 4 KB | `-z max-page-size=16384 -z separate-loadable-segments`. El aviso sigue saliendo: pendiente de revisar con la build de release |

**Enlaces simbólicos absolutos, sin convertirlos.** El kernel resuelve un enlace absoluto
(`/usr/bin/cc -> /etc/alternatives/cc`) contra la raíz de Android. El traductor no resuelve siempre, como PRoot
(por eso un `stat` le cuesta 88 µs), sino solo cuando hace falta:
- Si la llamada falla con ENOENT, ENOTDIR o ELOOP, resuelve la ruta componente a componente con los textos de los
  enlaces y la reintenta.
- Respeta las llamadas que no siguen el último enlace: `AT_SYMLINK_NOFOLLOW`, `O_NOFOLLOW`, `unlink`, `rename`,
  `readlink` y `lgetxattr`.
- Atiende las rutas absolutas y las relativas al directorio actual. Las relativas a otro descriptor quedan pendientes.
- La memoria para resolver se pide con `mmap`, porque el manejador puede correr en pilas de 16 KB.

**Enlaces duros.** Si `linkat` falla con EPERM o EACCES, que es como Android responde a las apps, se copia el
archivo creando el destino en exclusiva, igual que hacía `fdat.so`.

**Kali tal cual.** Con eso, Kali funciona a través del traductor **sin preparación previa**:
- Su propia glibc (2.43, frente a la 2.39 de Ubuntu), sin parchear.
- Sus 89 enlaces absolutos de `/etc/alternatives` sin convertir: `editor` abre `nano`.
- Python 3.14 y `apt-cache`.
- La matriz completa (la única «falla» es que Kali no trae `/usr/bin/cc`).

| matriz de comandos con el traductor | 200 procesos | `ls -R` |
|---|---|---|
| Ubuntu 24.04 | 302 ms | 33 ms |
| Kali Rolling (sin convertir enlaces) | 353 ms | 32 ms |

**Pendiente:**

1. ~~Integrarlo en la app~~ Hecho: el modo rápido de la app usa el traductor, en Ubuntu y en Kali, con `sudo`.
2. ~~Enlaces relativos a otro descriptor de directorio~~ Hecho: se lee su carpeta en `/proc/self/fd/N` y se
   resuelve desde ahí (`openat(fd, "x/y")` con un enlace absoluto por medio).
3. ~~Probar Go~~ Hecho: `fzf` (escrito en Go) se instala con `sudo apt` y funciona: Go hace sus llamadas
   directamente al kernel e instala sus propios manejadores de señales. GNOME: hecho (ver «Integración en la app»).
4. Revisar el aviso de 16 KB.
5. ~~VS Code (Electron) sin GPU~~ Hecho: su proceso de GPU ya arranca y dibuja con la Adreno (ANGLE sobre GLX,
   driver `kgsl`; comprobado en GNOME, 2026-12). Los avisos `eglGetMscRateANGLE: glXGetMscRateOML failed` del
   registro son inofensivos.

## Límites conocidos

- **Programas estáticos o en Go:** hacen las llamadas al sistema sin pasar por `libc`, así que ninguna
  traducción dentro del proceso los alcanza.
- **`apt` y `dpkg`:** necesitan fingir ser root (PRoot `-0`). La idea es seguir usando PRoot para instalar
  paquetes.
- **Usuario:** los procesos corren con el uid de la app (p. ej. 10419). Sin entrada en `/etc/passwd`,
  `xfce4-terminal` abría `/bin/sh` en vez de `bash`. Se añade
  `usuario:x:<uid>:<gid>:…:/home/usuario:/bin/bash` (y la línea de `group`), después de la entrada original
  de `usuario` (uid 1000, que usa PRoot). El uid de la app cambia con cada instalación limpia: la app debe
  escribirlo al arrancar.
- **`$0`** muestra la ruta real de Android (`/data/data/…/bin/bash`), porque fakechroot pasa así el nombre
  del programa. Es solo cosmético.
- **Llamadas internas de glibc:** lo que glibc abre por dentro (idiomas, conversión, `ld.so.cache`, el
  `RUNPATH` absoluto de algunas librerías) no pasa por fakechroot. Por ejemplo, el módulo de GIO de gvfs no
  encuentra `libgvfscommon.so` (solo es un aviso).
- **Sin probar:** GNOME sin PRoot, Kali, compiladores grandes y `npm`.

## Apps gráficas

Sobre el servidor X de la app, una app de Ubuntu lanzada sin PRoot funciona igual. `fakechroot` traduce el
socket `/tmp/.X11-unix/X0`. Además ve la GPU: `glxinfo` da OpenGL 4.6 sobre Zink y Turnip (Adreno 740),
lo mismo que con PRoot.

| prueba | con PRoot | sin PRoot |
|---|---|---|
| `xfce4-terminal` hasta que aparece la ventana | 618 ms | 548 ms |

Abrir la ventana mejora poco, porque el arranque de GTK pesa más que PRoot. Lo que cambia es lo que se ejecuta
**dentro**: una terminal lanzada sin PRoot hereda el entorno, así que todo lo que se escriba en ella corre sin
PRoot. En esa terminal, `find` de 10 893 archivos tardó 0,169 s y `git --version` 6 ms.

### Firefox

Firefox (versión del repositorio APT de Mozilla) arranca sin PRoot con las mismas variables que la app usa con
PRoot (`MOZ_SHM_NO_SEALS=1`, `MOZ_DISABLE_CONTENT_SANDBOX=1`). Para llegar ahí hubo que resolver tres
problemas, todos en la tabla de arriba: `/proc/self/exe`, `shm_open` y los idiomas. Los procesos de contenido
también arrancan (10 procesos vivos).

| arranque de Firefox (perfil nuevo, hasta que se ve la ventana) | ejecuciones |
|---|---|
| con PRoot | 2 563 / 2 585 / 2 515 ms |
| sin PRoot | 1 529 (caché fría) / 1 227 / 1 219 ms |

Sin PRoot arranca unas 2 veces más rápido. Avisos que quedan y que no impiden nada: `libmozsandbox.so` no se
precarga (es del sandbox, que está desactivado). El de gvfs (`libgvfscommon.so`) se resolvió después con el
arreglo de `RUNPATH`.

### El escritorio XFCE entero

La sesión completa (`xfce4-session`, `xfwm4`, panel con sus complementos, `xfdesktop`, Thunar, D-Bus, gvfs) corre
sin PRoot sobre el servidor X de la app. `build-support/bench/xfce-sesion.sh` pone las mismas variables que
`start.sh` (idioma, zona horaria, GPU Adreno) y lanza `dbus-launch startxfce4` con el uid de la app; `runuser`
no hace falta. Para probarlo, la app debug tiene el gancho `--es sesion fc|pb`: arranca el servidor X como
siempre y, en lugar de `start.sh`, lanza ese script con el lanzador sin PRoot (`fc`) o con PRoot (`pb`).

Tres arreglos fueron necesarios, todos en la tabla de arriba: `accept`, los enlaces duros (ICE) y `RUNPATH`.
Los dos últimos no matan nada: provocan esperas y fallos silenciosos, que es lo más difícil de encontrar.

| arranque de la sesión (desde `dbus-launch`) | panel visible | escritorio visible |
|---|---|---|
| con PRoot | 1 188 / 1 163 ms | 1 387 / 1 345 ms |
| sin PRoot | 471 / 485 ms | 595 / 620 ms |

Unas 2,3 veces más rápido. Un detalle para la integración: matar procesos de la app desde `adb shell run-as`
no funciona (otro dominio de SELinux); hay que hacerlo desde la propia app.

![xfce4-terminal lanzada sin PRoot dentro del escritorio XFCE: bash como usuario, find de 10 893 archivos en 0,169 s, git y gcc en milisegundos](img/terminal-sin-proot.jpg)

## Archivos (`build-support/bench/`)

| archivo | qué hace |
|---|---|
| `bench.sh`, `app-bench.sh` | benchmark de archivos y procesos, lanzado desde la app |
| `pb.sh`, `variantes.sh` | PRoot con opciones variables, para comparar |
| `syscalls.c` | qué llamadas mata el filtro seccomp de las apps |
| `parchear-glibc.ps1` | parchea `rseq` y `set_robust_list` en una copia de glibc |
| `fdat.c` | módulo `LD_PRELOAD` que corrige fakechroot (ver arriba); el binario va en `app/src/main/assets/rapido/` |
| `fc.sh` | lanzador sin PRoot (cargador + fakechroot + `fdat.so`) |
| `fc-prueba.sh` | matriz de comandos |
| `relink.sh` | convierte los enlaces absolutos en relativos |
| `xfce-sesion.sh` | sesión XFCE con las variables de `start.sh`; mide panel y escritorio |
| `sud.c`, `trap.c`, `statloop.c` | Syscall User Dispatch (no disponible), atrapar con seccomp y coste de `stat` |
| `../traductor/traductor.c`, `../traductor/tr.sh`, `../traductor/prueba-l2s.sh` | el traductor (fase 1), su lanzador de pruebas y la prueba de los enlaces de PRoot `--link2symlink` |
