package com.coddily.ubuntu

import android.content.Context
import android.system.Os
import java.io.File

/**
 * Modo rápido (experimental): el escritorio XFCE de Ubuntu sin PRoot. Explicado en docs/sin-proot.md.
 *
 * PRoot vigila cada llamada al sistema con ptrace. Aquí, en cambio, los programas se lanzan con el cargador de
 * glibc (libglibc-ld.so, en nativeLibraryDir: lo único que Android deja ejecutar) y las rutas se traducen dentro
 * de cada proceso con fakechroot (LD_PRELOAD) y nuestro fdat.so, que corrige sus fallos y esquiva el filtro
 * seccomp de las apps. El cargador y la libc van parcheados y siempre juntos (son de la misma versión de glibc).
 *
 * Lo que necesita root (apt, la configuración del sistema) sigue yendo con PRoot: start.sh prepara la sesión con
 * PRoot y aquí solo se lanza. En la sesión, `sudo` también ejecuta con PRoot.
 */
object Rapido {
    /** Preferencia del usuario. */
    @Volatile var activado = false

    /** Hecha la preparación con PRoot (fakechroot, enlaces relativos, hook de apt): ver rapido-setup.sh. */
    private const val MARCA = "root/.rapido-1-done"

    /** Por ahora solo XFCE en Ubuntu: GNOME y Kali sin probar (Kali trae otra glibc). */
    fun aplica(f: Flavor) = f == Flavor.Xfce

    fun preparado(root: File) = File(root, MARCA).exists()

    /** Carpetas que los binarios piden por RUNPATH absoluto: el cargador no las traduce (salen de `readelf -d`). */
    private val runpath = listOf(
        "usr/lib/aarch64-linux-gnu/pulseaudio", "usr/lib/aarch64-linux-gnu/gvfs", "usr/lib/aarch64-linux-gnu/systemd",
        "usr/lib/aarch64-linux-gnu/pipewire-0.3", "usr/lib/aarch64-linux-gnu/samba", "usr/lib/aarch64-linux-gnu/libproxy",
        "usr/lib/aarch64-linux-gnu/mutter-14", "usr/lib/gnome-shell", "usr/lib/gnome-settings-daemon-46", "usr/libexec/sudo",
        "usr/lib/man-db", "usr/lib/aarch64-linux-gnu/tracker-3.0", "usr/lib/aarch64-linux-gnu/tracker-miners-3.0",
        "usr/lib/aarch64-linux-gnu/libunity",
    )

    /**
     * Antes de cada sesión: la libc parcheada y fdat.so en files/fastlib (si la app cambió), el usuario de la app
     * en /etc/passwd (su uid cambia con cada instalación limpia) y el `sudo` que ejecuta con PRoot.
     */
    fun preparar(ctx: Context, root: File, proot: Proot) {
        val fast = File(ctx.filesDir, "fastlib").apply { mkdirs() }
        val version = ctx.packageManager.getPackageInfo(ctx.packageName, 0).lastUpdateTime.toString()
        val marca = File(fast, ".version")
        if (!marca.exists() || marca.readText() != version) {
            for (n in listOf("libc.so.6", "fdat.so"))
                ctx.assets.open("rapido/$n").use { i -> File(fast, n).outputStream().use { i.copyTo(it) } }
            marca.writeText(version)
        }
        File(ctx.filesDir, "shm").mkdirs()

        // Sin entrada para el uid real, la terminal abría sh en vez de bash y `whoami` fallaba
        val uid = Os.getuid(); val gid = Os.getgid()
        val passwd = File(root, "etc/passwd"); val group = File(root, "etc/group")
        if (passwd.readLines().none { it.split(':').getOrNull(2) == "$uid" })
            passwd.appendText("usuario:x:$uid:$gid::/home/usuario:/bin/bash\n")
        if (group.readLines().none { it.split(':').getOrNull(2) == "$gid" })
            group.appendText("usuario:x:$gid:\n")

        // sudo: sin PRoot no hay root. Ejecuta la orden con PRoot (-0), como el modo normal. Se escribe en cada
        // sesión porque las rutas de la app cambian al actualizarla. Solo está en el PATH del modo rápido.
        val bin = File(root, "usr/local/lib/ubuntu-movil/rapido").apply { mkdirs() }
        fun q(s: String) = "'" + s.replace("'", "'\\''") + "'"
        val env = proot.env().map { (k, v) -> q("$k=$v") }.joinToString(" ")
        File(bin, "sudo").apply {
            writeText("""
                |#!/bin/sh
                |# sudo del modo rápido de Ubuntu Móvil (lo genera la app): ejecuta la orden con PRoot como root.
                |while [ ${'$'}# -gt 0 ]; do
                |  case "${'$'}1" in
                |    --) shift; break ;;
                |    -u|-g|-C|-D|-h|-p|-r|-t|-U|-T) shift 2 ;;
                |    -*) shift ;;
                |    *) break ;;
                |  esac
                |done
                |[ ${'$'}# -gt 0 ] || { echo "uso: sudo <orden>" >&2; exit 1; }
                |# env -i limpia el entorno del modo rápido; la ruta de proot puede tener «=» (la carpeta de la app
                |# acaba en «==») y env la tomaría por una variable: la lanza el sh de Android.
                |exec /usr/bin/env -i $env /system/bin/sh -c 'exec "${'$'}@"' sh ${proot.argv(root).joinToString(" ") { q(it) }} \
                |  -w "${'$'}PWD" /usr/bin/env -i HOME=/root TERM="${'$'}TERM" LANG="${'$'}LANG" DISPLAY="${'$'}DISPLAY" \
                |  PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin "${'$'}@"
                |""".trimMargin())
            setExecutable(true)
        }
    }

    /** bash dentro de Ubuntu sin PRoot, con todo el entorno del modo rápido. */
    fun proceso(ctx: Context, root: File, script: String): ProcessBuilder {
        val ld = File(ctx.applicationInfo.nativeLibraryDir, "libglibc-ld.so").path
        val fast = File(ctx.filesDir, "fastlib").path
        val r = root.path
        val libs = (listOf(fast, "$r/usr/lib/aarch64-linux-gnu", "$r/lib/aarch64-linux-gnu") +
            runpath.map { "$r/$it" }.filter { File(it).isDirectory }).joinToString(":")
        return ProcessBuilder(ld, "--library-path", libs, "$r/usr/bin/bash", "-c", script)
            .directory(File(root, "root")).apply {
                environment().apply {
                    clear()
                    put("FAKECHROOT", "true"); put("FAKECHROOT_BASE", r)
                    put("FAKECHROOT_ELFLOADER", ld); put("FAKECHROOT_LDLIBPATH", libs)
                    // /dev, /proc y /sys son los reales; /data, /system y /apex, rutas de Android (sin /data falla cp -r)
                    put("FAKECHROOT_EXCLUDE_PATH", "/dev:/proc:/sys:/data:/system:/apex")
                    put("LD_LIBRARY_PATH", libs)
                    put("LD_PRELOAD", "$fast/fdat.so:$r/usr/lib/aarch64-linux-gnu/fakechroot/libfakechroot.so")
                    put("PATH", "/usr/local/lib/ubuntu-movil/rapido:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin")
                    put("HOME", "/root"); put("LANG", "C.UTF-8"); put("SHELL", "/bin/bash")
                    // glibc abre idiomas, conversiones y zonas horarias con llamadas internas que fakechroot no ve
                    put("LOCPATH", "$r/usr/lib/locale"); put("GCONV_PATH", "$r/usr/lib/aarch64-linux-gnu/gconv")
                    put("TZDIR", "$r/usr/share/zoneinfo")
                    put("FDAT_SHM", File(ctx.filesDir, "shm").path) // lo que PRoot monta como /dev/shm
                }
            }
    }
}
