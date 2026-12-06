package com.coddily.ubuntu

import android.content.Context
import android.system.Os
import java.io.File

/** Ejecuta el proot que viaja como libproot.so en nativeLibraryDir (único sitio desde donde Android permite exec). */
class Proot(ctx: Context) {
    private val lib = File(ctx.applicationInfo.nativeLibraryDir)
    val libproot = File(lib, "libproot.so").path
    private val shim = File(ctx.filesDir, "lib").apply { mkdirs() }
    val tmp = File(ctx.filesDir, "tmp").apply { mkdirs() }
    private val sys = File(ctx.filesDir, "sysdata").apply { mkdirs() }

    /** Montajes extra "origen:destino" dentro de Ubuntu (ideas tomadas de proot-distro). */
    val binds: List<String>

    init {
        // proot pide libtalloc.so.2, pero un APK solo puede llevar libXXX.so: puente con symlink
        val link = File(shim, "libtalloc.so.2")
        link.delete() // la ruta de nativeLibraryDir cambia en cada actualización: recrear siempre
        Os.symlink(File(lib, "libtalloc.so").path, link.path)

        // LLVM (llvmpipe, el OpenGL por software) elige CPU por "CPU part": en Snapdragon 8 Gen 2+
        // eso implica SVE, que el chip trae apagado -> SIGILL en GNOME. Nos presentamos como Cortex-A76.
        val cpuinfo = fake("cpuinfo", File("/proc/cpuinfo").readLines().joinToString("\n", postfix = "\n") {
            if (it.startsWith("CPU part")) "CPU part\t: 0xd0b" else it
        })

        // /dev/shm fuera del rootfs: si saliera de rootfs/tmp, Ubuntu podría cambiarlo por un symlink
        val shm = File(ctx.filesDir, "shm").apply { mkdirs() }
        val empty = File(sys, "empty").apply { mkdirs() }
        binds = buildList {
            add("/dev/urandom:/dev/random")
            add("${shm.path}:/dev/shm")
            add("${empty.path}:/sys/fs/selinux") // que Ubuntu no crea que tiene SELinux activo
            add("$cpuinfo:/proc/cpuinfo")
            // Android no deja leer estos /proc: top, uptime, el monitor del sistema, Chromium… los necesitan
            for ((real, content) in procStubs()) {
                if (runCatching { File(real).inputStream().use { it.read() } }.isFailure)
                    add("${fake(real.replace('/', '_'), content)}:$real")
            }
        }
    }

    private fun fake(name: String, content: String) = File(sys, name).apply { writeText(content) }.path

    private fun procStubs(): Map<String, String> {
        val n = Runtime.getRuntime().availableProcessors()
        val u = Os.uname()
        // Contadores fijos y coherentes entre sí: cada CPU ~100 s encendida y casi siempre ociosa
        val stat = buildString {
            append("cpu  ${100 * n} 0 ${100 * n} ${10000 * n} ${10 * n} 0 0 0 0 0\n")
            repeat(n) { append("cpu$it 100 0 100 10000 10 0 0 0 0 0\n") }
            append("intr 0\nctxt 0\nbtime ${System.currentTimeMillis() / 1000 - 102}\n")
            append("processes 1000\nprocs_running 1\nprocs_blocked 0\n")
        }
        return mapOf(
            "/proc/loadavg" to "0.30 0.20 0.10 1/200 1000\n",
            "/proc/stat" to stat,
            "/proc/uptime" to "102.00 ${100 * n}.00\n",
            "/proc/version" to "Linux version ${u.release} (android) ${u.version}\n",
            "/proc/vmstat" to "nr_free_pages 0\npgpgin 0\npgpgout 0\npswpin 0\npswpout 0\n",
            "/proc/sys/kernel/cap_last_cap" to "40\n",
            "/proc/sys/fs/inotify/max_user_watches" to "8192\n",
            "/proc/sys/kernel/overflowuid" to "65534\n",
            "/proc/sys/kernel/overflowgid" to "65534\n",
            // Sin PCI: libpci termina el programa si no puede leerla (la prueba de GPU de Firefox moría ahí)
            "/proc/bus/pci/devices" to "",
        )
    }

    fun env() = mapOf(
        "LD_LIBRARY_PATH" to "$lib:$shim",
        "PROOT_LOADER" to File(lib, "libproot-loader.so").path,
        "PROOT_TMP_DIR" to tmp.path,
    )

    /**
     * Servidor virgl (de Termux): corre fuera de proot, como proceso de Android, y dibuja con la GPU
     * del teléfono (OpenGL ES nativo vía gl4es). Ubuntu le habla por el socket /tmp/.virgl_test
     * con GALLIUM_DRIVER=virpipe. Devuelve false si no levantó: Ubuntu sigue con llvmpipe (CPU).
     */
    fun startVirgl(rootfs: File, log: File): Boolean {
        val sock = File(rootfs, "tmp/.virgl_test").apply { delete() }
        val pb = ProcessBuilder(File(lib, "libvirgl_server.so").path, "--socket-path", sock.path)
            .redirectErrorStream(true).redirectOutput(log)
        pb.environment()["LD_LIBRARY_PATH"] = lib.path
        pb.start()
        repeat(30) { if (sock.exists()) return true; Thread.sleep(100) }
        return false
    }
}

/** proot con sus opciones y montajes, hasta antes del directorio de trabajo y el programa. */
fun Proot.argv(rootfs: File): List<String> =
    listOf(libproot, "-r", rootfs.path, "-0", "--link2symlink", "--kill-on-exit", "--sysvipc", "-L",
        "-b", "/dev", "-b", "/proc", "-b", "/sys") + binds.flatMap { listOf("-b", it) }

/** Ejecuta [script] con bash dentro del rootfs de Ubuntu, pasando cada línea de salida a [onLine]. */
fun Proot.shell(rootfs: File, script: String, onLine: (String) -> Unit): Int {
    File(rootfs, "tmp").mkdirs()
    val pb = ProcessBuilder(
        argv(rootfs) +
            listOf("-w", "/root", "/usr/bin/env", "-i", "HOME=/root", "TERM=xterm-256color", "LANG=C.UTF-8",
                "PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin",
                "/bin/bash", "-c", script),
    ).redirectErrorStream(true)
    pb.environment().putAll(env())
    val p = pb.start()
    p.inputStream.bufferedReader().forEachLine(onLine)
    return p.waitFor()
}
