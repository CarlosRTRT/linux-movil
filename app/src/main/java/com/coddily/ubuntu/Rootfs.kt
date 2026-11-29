package com.coddily.ubuntu

import android.content.Context
import android.system.Os
import org.apache.commons.compress.archivers.tar.TarArchiveInputStream
import java.io.File
import java.net.URL
import java.util.zip.GZIPInputStream

object Rootfs {
    const val URL = "https://cdimage.ubuntu.com/ubuntu-base/releases/24.04/release/ubuntu-base-24.04.5-base-arm64.tar.gz"

    fun dir(ctx: Context) = File(ctx.filesDir, "rootfs")
    fun installed(ctx: Context) = File(dir(ctx), "etc/os-release").exists()

    /** Descarga y extrae Ubuntu Base, y deja DNS/hosts listos. Android prohíbe hardlinks: se copian. */
    fun install(ctx: Context, log: (String) -> Unit, progress: (Float) -> Unit = {}) {
        val tgz = File(ctx.cacheDir, "ubuntu.tar.gz")
        val root = dir(ctx).apply { deleteRecursively(); mkdirs() }
        log("Descargando $URL")
        val conn = URL(URL).openConnection()
        val total = conn.contentLengthLong
        conn.getInputStream().use { i -> tgz.outputStream().use { o ->
            val buf = ByteArray(1 shl 16); var done = 0L; var next = 0L
            while (true) {
                val n = i.read(buf); if (n < 0) break
                o.write(buf, 0, n); done += n
                if (done >= next) { log("  ${done shr 20} / ${total shr 20} MB"); if (total > 0) progress(done.toFloat() / total); next += 1 shl 20 }
            }
        } }
        log("Extrayendo…")
        var count = 0
        val base = root.toPath()
        TarArchiveInputStream(GZIPInputStream(tgz.inputStream().buffered())).use { tar ->
            while (true) {
                val e = tar.nextEntry ?: break
                val name = e.name.removePrefix("./").trimEnd('/')
                if (name.isEmpty()) continue
                val f = File(root, name)
                if (!f.toPath().normalize().startsWith(base)) continue // zip-slip
                f.parentFile?.mkdirs()
                when {
                    e.isDirectory -> f.mkdirs()
                    e.isSymbolicLink -> { f.delete(); Os.symlink(e.linkName, f.path) }
                    e.isLink -> File(root, e.linkName.removePrefix("./")).copyTo(f, overwrite = true)
                    e.isFile -> f.outputStream().use { tar.copyTo(it) }
                    else -> continue // dispositivos: los aporta proot con -b /dev
                }
                if (!e.isSymbolicLink) Os.chmod(f.path, (e.mode and 0xFFF) or 448) // u+rwx: poder seguir escribiendo
                if (++count % 2000 == 0) log("  $count entradas")
            }
        }
        tgz.delete()
        File(root, "etc/resolv.conf").run { delete(); writeText("nameserver 1.1.1.1\nnameserver 8.8.8.8\n") }
        File(root, "etc/hosts").writeText("127.0.0.1 localhost\n::1 localhost\n")
        log("Ubuntu base listo ($count entradas)")
    }
}
