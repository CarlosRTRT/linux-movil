package com.coddily.ubuntu

import android.content.Context
import android.system.Os
import org.apache.commons.compress.archivers.tar.TarArchiveInputStream
import org.apache.commons.compress.compressors.xz.XZCompressorInputStream
import java.io.File
import java.io.IOException
import java.net.URL
import java.nio.file.FileVisitResult
import java.nio.file.Files
import java.nio.file.Path
import java.nio.file.SimpleFileVisitor
import java.nio.file.attribute.BasicFileAttributes
import java.security.MessageDigest
import java.util.zip.GZIPInputStream

/** Sistemas instalables. Cada uno vive en su propia carpeta y se puede borrar sin tocar el otro. */
enum class Distro(val title: String, private val dirName: String, val url: String, private val sums: String, private val strip: String) {
    Ubuntu("Ubuntu", "rootfs",
        "https://cdimage.ubuntu.com/ubuntu-base/releases/24.04/release/ubuntu-base-24.04.5-base-arm64.tar.gz",
        "https://cdimage.ubuntu.com/ubuntu-base/releases/24.04/release/SHA256SUMS", ""),
    // Sistema base oficial de Kali para ARM64 (el de NetHunter, sin escritorio); sus archivos van en kali-arm64/
    Kali("Kali Linux", "rootfs-kali",
        "https://kali.download/nethunter-images/current/rootfs/kali-nethunter-rootfs-minimal-arm64.tar.xz",
        "https://kali.download/nethunter-images/current/rootfs/SHA256SUMS", "kali-arm64/");

    fun dir(ctx: Context) = File(ctx.filesDir, dirName)
    fun installed(ctx: Context) = File(dir(ctx), "etc/os-release").exists()

    /** Descarga, verifica y extrae el sistema base, y deja DNS/hosts listos. Android prohíbe hardlinks: se copian. */
    fun install(ctx: Context, log: (String) -> Unit, progress: (Float) -> Unit = {}) {
        val archive = File(ctx.cacheDir, url.substringAfterLast('/'))
        val root = dir(ctx)
        Rootfs.wipe(root); root.mkdirs()
        log("Descargando $url")
        val conn = URL(url).openConnection()
        val total = conn.contentLengthLong
        val sha = MessageDigest.getInstance("SHA-256")
        conn.getInputStream().use { i -> archive.outputStream().use { o ->
            val buf = ByteArray(1 shl 16); var done = 0L; var next = 0L
            while (true) {
                val n = i.read(buf); if (n < 0) break
                o.write(buf, 0, n); sha.update(buf, 0, n); done += n
                if (done >= next) { log("  ${done shr 20} / ${total shr 20} MB"); if (total > 0) progress(done.toFloat() / total); next += 1 shl 20 }
            }
        } }
        // Suma publicada junto al archivo: detecta descargas corruptas o cortadas
        val expected = URL(sums).readText().lines()
            .firstOrNull { it.trim().endsWith(archive.name) }?.substringBefore(' ')?.trim()
        val got = sha.digest().joinToString("") { "%02x".format(it) }
        if (expected != got) { archive.delete(); error("La descarga de $title no coincide con su suma SHA-256") }

        log("Extrayendo…")
        var count = 0
        val base = root.toPath()
        val stream = archive.inputStream().buffered().let {
            if (archive.name.endsWith(".xz")) XZCompressorInputStream(it) else GZIPInputStream(it)
        }
        TarArchiveInputStream(stream).use { tar ->
            while (true) {
                val e = tar.nextEntry ?: break
                val name = e.name.removePrefix("./").removePrefix(strip).trimEnd('/')
                if (name.isEmpty()) continue
                val f = File(root, name)
                if (!f.toPath().normalize().startsWith(base)) continue // zip-slip
                f.parentFile?.mkdirs()
                when {
                    e.isDirectory -> f.mkdirs()
                    e.isSymbolicLink -> { f.delete(); Os.symlink(e.linkName, f.path) }
                    e.isLink -> File(root, e.linkName.removePrefix("./").removePrefix(strip)).copyTo(f, overwrite = true)
                    e.isFile -> f.outputStream().use { tar.copyTo(it) }
                    else -> continue // dispositivos: los aporta proot con -b /dev
                }
                if (!e.isSymbolicLink) Os.chmod(f.path, (e.mode and 0xFFF) or 448) // u+rwx: poder seguir escribiendo
                if (++count % 2000 == 0) log("  $count entradas")
            }
        }
        archive.delete()
        File(root, "etc/resolv.conf").run { delete(); writeText("nameserver 1.1.1.1\nnameserver 8.8.8.8\n") }
        File(root, "etc/hosts").writeText("127.0.0.1 localhost\n::1 localhost\n")
        log("$title base listo ($count entradas)")
    }
}

object Rootfs {
    /**
     * Borra un sistema entero sin seguir enlaces simbólicos: un enlace de Linux puede apuntar a rutas de
     * Android (p. ej. /sdcard) y deleteRecursively de Kotlin entraría en ellas. Da permiso de escritura a cada
     * carpeta antes de vaciarla (apt deja algunas en solo lectura).
     */
    fun wipe(dir: File) {
        if (!dir.exists()) return
        fun open(f: File) { f.setReadable(true, true); f.setWritable(true, true); f.setExecutable(true, true) }
        fun delete(p: Path) { runCatching { Files.deleteIfExists(p) } } // uno rebelde no detiene el resto
        open(dir)
        Files.walkFileTree(dir.toPath(), object : SimpleFileVisitor<Path>() {
            override fun preVisitDirectory(d: Path, a: BasicFileAttributes): FileVisitResult { open(d.toFile()); return FileVisitResult.CONTINUE }
            override fun visitFile(f: Path, a: BasicFileAttributes): FileVisitResult { delete(f); return FileVisitResult.CONTINUE }
            override fun visitFileFailed(f: Path, e: IOException): FileVisitResult {
                // Carpeta sin permiso de lectura: no se pudo listar. Abrirla y volver a intentarlo.
                val file = f.toFile()
                if (Files.isDirectory(f, java.nio.file.LinkOption.NOFOLLOW_LINKS)) open(file)
                if (f != dir.toPath() && Files.isDirectory(f, java.nio.file.LinkOption.NOFOLLOW_LINKS) && file.canRead()) wipe(file)
                else delete(f)
                return FileVisitResult.CONTINUE
            }
            override fun postVisitDirectory(d: Path, e: IOException?): FileVisitResult { delete(d); return FileVisitResult.CONTINUE }
        })
    }
}
