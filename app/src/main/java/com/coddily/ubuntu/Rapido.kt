package com.coddily.ubuntu

import android.content.Context
import android.system.Os
import java.io.File

/**
 * Modo rápido (experimental): el escritorio (Ubuntu XFCE, Ubuntu GNOME o Kali) sin PRoot. Explicado en docs/sin-proot.md.
 *
 * PRoot vigila cada llamada al sistema con ptrace. El modo rápido usa nuestro traductor (libtraductor.so,
 * build-support/traductor): un filtro seccomp atrapa solo las llamadas con rutas y las traduce dentro del propio
 * proceso. Funciona con la glibc de cada sistema tal cual y sin preparar nada.
 *
 * Lo que necesita root (apt, la configuración del sistema) sigue yendo con PRoot: start.sh prepara la sesión con
 * PRoot y aquí solo se lanza. En la sesión, `sudo` pide la orden a un servidor que arranca el traductor y que la
 * ejecuta con PRoot.
 */
object Rapido {
    /** Preferencia del usuario. */
    @Volatile var activado = false

    /** GNOME en Wayland, sin servidor X (experimental; preferencia del usuario). Solo GNOME en modo rápido con GPU:
     * sesion-wayland.sh, puente (build-support/wayland) y [WaylandActivity]. */
    @Volatile var wayland = false
    fun aplicaWayland(f: Flavor) = activado && f == Flavor.Gnome

    /** Programas de Windows con Wine (experimental; preferencia del usuario): wine-setup.sh. Solo Ubuntu (los paquetes
     * son de su versión) en modo rápido con GPU (DXVK necesita Vulkan). */
    @Volatile var wine = false
    fun aplicaWine(f: Flavor) = activado && f.distro == Distro.Ubuntu && Gpu.usar()

    /** Ubuntu XFCE, Ubuntu GNOME y Kali. */
    fun aplica(f: Flavor) = f == Flavor.Xfce || f == Flavor.Gnome || f == Flavor.Kali

    /** Antes de cada sesión: el usuario de la app en /etc/passwd y la orden de PRoot para el servidor de sudo. */
    fun preparar(ctx: Context, root: File, proot: Proot) {
        // Sin entrada para el uid real, la terminal abría sh en vez de bash y `whoami` fallaba
        val uid = Os.getuid(); val gid = Os.getgid()
        val passwd = File(root, "etc/passwd"); val group = File(root, "etc/group")
        if (passwd.readLines().none { it.split(':').getOrNull(2) == "$uid" })
            passwd.appendText("usuario:x:$uid:$gid::/home/usuario:/bin/bash\n")
        if (group.readLines().none { it.split(':').getOrNull(2) == "$gid" })
            group.appendText("usuario:x:$gid:\n")

        // sudo: el traductor reconoce esta ruta y pide la orden a su servidor. El archivo solo tiene que existir y
        // ser ejecutable. Solo está en el PATH del modo rápido.
        File(root, "usr/local/lib/ubuntu-movil/rapido").mkdirs()
        File(root, "usr/local/lib/ubuntu-movil/rapido/sudo").apply {
            writeText("#!/bin/sh\n# sudo del modo rápido de Ubuntu Móvil: lo atiende el traductor (ver docs/sin-proot.md)\nexit 1\n")
            setExecutable(true)
        }
        // La orden de PRoot para el servidor de sudo: variables, una cadena vacía y los argumentos, separados por \0.
        // Se escribe en cada sesión: cambia con el sistema elegido y con las rutas de la app al actualizarla.
        val cfg = proot.env().map { (k, v) -> "$k=$v" } + "" + proot.argv(root)
        File(ctx.filesDir, "sudo-proot").writeText(cfg.joinToString("\u0000", postfix = "\u0000"))
    }

    /** bash dentro del sistema, sin PRoot, a través del traductor. */
    fun proceso(ctx: Context, root: File, script: String): ProcessBuilder =
        ProcessBuilder(File(ctx.applicationInfo.nativeLibraryDir, "libtraductor.so").path, "1", root.path,
            "/bin/bash", "bash", "-c", script)
            .directory(File(root, "root")).apply {
                environment().apply {
                    clear()
                    put("PATH", "/usr/local/lib/ubuntu-movil/rapido:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin")
                    put("HOME", "/root"); put("PWD", "/root"); put("LANG", "C.UTF-8")
                    put("SHELL", "/bin/bash"); put("TERM", "xterm-256color")
                }
            }
}
