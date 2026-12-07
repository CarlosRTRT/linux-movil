package com.coddily.ubuntu

import android.content.Context
import android.content.Intent
import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipFile
import java.util.zip.ZipOutputStream

/**
 * Servidor X integrado (termux-x11, GPL-3). Corre en un proceso aparte lanzado con app_process,
 * con nuestro uid; su pantalla (com.termux.x11.MainActivity) vive dentro de nuestra app.
 * Las apps de Ubuntu se conectan a DISPLAY=:0 y pueden usar la GPU por DRI3.
 */
object X11 {
    /** Copia del APK con solo los .dex (ver XServerMain). Se rehace cuando cambia el APK. */
    private fun dexOnlyApk(ctx: Context): File {
        val src = File(ctx.applicationInfo.sourceDir)
        val dir = File(ctx.filesDir, "x11").apply { mkdirs() }
        val out = File(dir, "server-${src.lastModified()}.apk")
        if (out.exists()) return out
        dir.listFiles()?.forEach { it.delete() } // versiones de APKs anteriores
        ZipFile(src).use { zip ->
            ZipOutputStream(out.outputStream()).use { zo ->
                zip.entries().asSequence().filter { it.name.matches(Regex("classes\\d*\\.dex")) }.forEach { e ->
                    zo.putNextEntry(ZipEntry(e.name))
                    zip.getInputStream(e).use { it.copyTo(zo) }
                    zo.closeEntry()
                }
            }
        }
        out.setReadOnly()
        return out
    }

    /** Arranca el servidor X :0. Su socket aparece en el /tmp de Ubuntu. */
    fun start(ctx: Context, rootfs: File, log: File): Process {
        File(rootfs, "tmp/.X11-unix/X0").delete()
        // Sin -legacy-drawing: ese modo sube la pantalla entera en cada cuadro y parpadeaba.
        // Sin MIT-SHM: la memoria compartida que crean las apps dentro de proot no la puede leer el
        // servidor (fuera de proot), y los compositores (GNOME, xfwm4) mostraban ventanas vacías.
        val pb = ProcessBuilder("/system/bin/app_process", "-Xnoimage-dex2oat", "/",
            "com.coddily.ubuntu.XServerMain", ":0", "-extension", "MIT-SHM")
            .redirectErrorStream(true).redirectOutput(log)
        pb.environment().apply {
            put("CLASSPATH", dexOnlyApk(ctx).path)
            put("TMPDIR", File(rootfs, "tmp").path)
            put("XLORIE_LIB", File(ctx.applicationInfo.nativeLibraryDir, "libXlorie.so").path)
            if (File(rootfs, "root/.x11-debug").exists()) put("TERMUX_X11_DEBUG", "1")
            // Mostrar directamente los búferes a pantalla completa que entrega Mesa (GNOME, juegos) en vez de copiarlos
            // primero a la pantalla raíz. termux-x11 lo desactiva con Turnip ("no funciona bien"): era la compresión
            // UBWC, que ya va desactivada. S23, glmark2 a pantalla completa: 212 -> 268 FPS.
            put("TERMUX_X11_FORCE_FLIP", "1")
            // Flip también cuando la app no espera al refresco (Vulkan en modo immediate, que usamos para que GNOME no se
            // congele): sin esto Present copiaba cada cuadro con la CPU. XFCE, glmark2 a pantalla completa: 277 -> 720 FPS
            // y el servidor X de un núcleo al 100 % a ~14 %. Ver docs/presentacion-sin-copias.md (tanda 3).
            put("TERMUX_X11_ASYNC_FLIP", "1")
            // Los búferes que pide el OpenGL de gnome-shell por DRI3 van en AHardwareBuffer: Android los muestra sin que el
            // servidor los copie. glmark2 en ventana dentro de GNOME: 1559 -> 1833 FPS, servidor X de 143 % a 99 %.
            put("TERMUX_X11_AHB_PIXMAPS", "1")
            // Copias de ventanas con la GPU (EXA) cuando origen y destino son AHardwareBuffer: el cuadro que presenta una app
            // con nuestro OpenGL, su ventana y el marco de mutter. glmark2 en ventana a 120 Hz: servidor X de 58 % a 35 %.
            put("TERMUX_X11_GPU_COPY", "1")
            // Pruebas: variables extra para el servidor X (una por línea, NOMBRE=valor), sin recompilar
            File(rootfs, "root/.x11-env").takeIf { it.exists() }?.readLines()?.forEach { l ->
                l.split('=', limit = 2).takeIf { it.size == 2 && it[0].isNotBlank() }?.let { put(it[0].trim(), it[1].trim()) }
            }
        }
        return pb.start()
    }

    /** Espera a que el servidor abra su socket. */
    fun awaitReady(rootfs: File, timeoutMs: Long = 10_000): Boolean {
        val sock = File(rootfs, "tmp/.X11-unix/X0")
        val end = System.currentTimeMillis() + timeoutMs
        while (System.currentTimeMillis() < end) { if (sock.exists()) return true; Thread.sleep(100) }
        return false
    }

    /** Ancho que tendrá el escritorio en horizontal según los ajustes de la pantalla (native / scaled / exact / custom). */
    fun width(ctx: Context): Int {
        val p = ctx.getSharedPreferences("${ctx.packageName}_preferences", Context.MODE_PRIVATE)
        val dm = ctx.resources.displayMetrics
        val largo = maxOf(dm.widthPixels, dm.heightPixels)
        return when (p.getString("displayResolutionMode", "scaled")) {
            "native" -> largo
            "exact" -> p.getString("displayResolutionExact", "")!!.substringBefore('x').toIntOrNull() ?: largo
            "custom" -> p.getString("displayResolutionCustom", "")!!.substringBefore('x').toIntOrNull() ?: largo
            else -> largo * 100 / p.getInt("displayScale", 160).coerceAtLeast(30)
        }
    }

    /** Abre la pantalla del escritorio (la actividad de termux-x11 integrada). */
    fun show(ctx: Context) {
        // Primera vez: como se veía en VNC. Después se respeta lo que el usuario cambie en sus ajustes.
        val p = ctx.getSharedPreferences("${ctx.packageName}_preferences", Context.MODE_PRIVATE)
        if (!p.getBoolean("movil_defaults", false)) p.edit()
            .putBoolean("fullscreen", true)
            .putBoolean("hideCutout", true)
            .putString("forceOrientation", "landscape")
            .putBoolean("additionalKbdVisible", false) // vuelve deslizando hacia abajo; atrás = teclado
            .putString("displayResolutionMode", "scaled")
            .putInt("displayScale", 160) // 3088x1440 -> 1930x900, igual que en VNC
            .putBoolean("movil_defaults", true)
            .apply()
        ctx.startActivity(Intent().setClassName(ctx, "com.termux.x11.MainActivity").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }
}
