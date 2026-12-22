package com.coddily.ubuntu

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.system.Os
import android.system.OsConstants
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import java.io.File
import java.security.SecureRandom
import kotlin.concurrent.thread
import kotlin.math.roundToInt
import kotlin.random.asKotlinRandom

enum class Phase {
    Idle, Downloading, Installing, Starting, Ready, Error, Wiping;
    val busy get() = this == Downloading || this == Installing || this == Starting || this == Wiping
}

/** Escritorios que se pueden elegir. Los de Ubuntu comparten su sistema; Kali tiene el suyo. */
enum class Flavor(val title: String, val blurb: String, val setup: String, val marker: String, val distro: Distro) {
    Xfce("Ubuntu XFCE", "Ligero y rápido. Arranca en segundos.", "setup.sh", "root/.setup-done", Distro.Ubuntu),
    Gnome("Ubuntu GNOME", "El escritorio original de Ubuntu, con su dock, sus animaciones y su estilo. Usa más memoria que XFCE.",
        "setup-gnome.sh", "root/.setup-gnome-done", Distro.Ubuntu),
    Kali("Kali Linux", "Distribución para seguridad y pruebas de penetración, con escritorio XFCE. Sistema aparte (otros ~4 GB).",
        "setup-kali.sh", "root/.setup-kali-done", Distro.Kali);

    fun installed(ctx: Context) = File(distro.dir(ctx), marker).exists()
}

/** Estado del escritorio, observado por la UI. */
object Desktop {
    var flavor by mutableStateOf(Flavor.Xfce)
    var phase by mutableStateOf(Phase.Idle)
    var progress by mutableStateOf<Float?>(null) // null = progreso indeterminado
    var detail by mutableStateOf("")
    var password = ""
    /** true: la sesión usa el servidor X integrado (se ve con X11.show); false: VNC en el WebView */
    @Volatile var x11 = false
    /** true: GNOME en Wayland, sin servidor X (se ve con [WaylandActivity]) */
    @Volatile var wayland = false

    fun url() = "http://127.0.0.1:6080/vnc.html?autoconnect=true&resize=scale&quality=7&compression=0&reconnect=true&show_dot=true&password=$password"

    /** La UI abre el escritorio al quedar listo solo si se acaba de pedir Iniciar. */
    @Volatile var openWhenReady = false

    fun start(ctx: Context) {
        openWhenReady = true
        ctx.startForegroundService(Intent(ctx, DesktopService::class.java))
    }
    fun stop(ctx: Context) = ctx.stopService(Intent(ctx, DesktopService::class.java))

    /** Mata todo proceso de nuestro uid salvo la app: proot y todo lo que lanzó dentro. */
    fun killAll() {
        val me = android.os.Process.myPid(); val uid = android.os.Process.myUid()
        File("/proc").listFiles()?.forEach { f ->
            val pid = f.name.toIntOrNull() ?: return@forEach
            if (pid != me && runCatching { Os.stat(f.path).st_uid == uid }.getOrDefault(false))
                runCatching { Os.kill(pid, OsConstants.SIGKILL) }
        }
    }
}

private const val ACTION_STOP = "com.coddily.ubuntu.STOP"

/** Servicio en primer plano: instala lo que falte y mantiene vivo el escritorio. */
class DesktopService : Service() {
    private var worker: Thread? = null
    @Volatile private var stopped = false

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) { stopSelf(); return START_NOT_STICKY } // botón de la notificación
        val type = if (Build.VERSION.SDK_INT >= 34) ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE else 0
        ServiceCompat.startForeground(this, 1, notification("Preparando…"), type)
        if (worker == null) worker = thread {
            runCatching { work() }.onFailure {
                AppLog.add("ERROR: $it")
                Desktop.phase = Phase.Error; Desktop.detail = it.message ?: it.toString()
            }
            stopSelf()
        }
        return START_NOT_STICKY
    }

    private fun set(phase: Phase, detail: String, progress: Float? = null) {
        Desktop.phase = phase; Desktop.detail = detail; Desktop.progress = progress
        getSystemService(NotificationManager::class.java).notify(1, notification(detail))
    }

    private fun work() {
        AppLog.add(">> Servicio iniciado")
        val flavor = Desktop.flavor
        val distro = flavor.distro
        val root = distro.dir(this)
        val proot = Proot(this)
        Desktop.killAll() // restos de una sesión anterior
        AppLog.add(">> proot preparado")
        if (!distro.installed(this)) {
            set(Phase.Downloading, "Descargando ${distro.title}…", 0f)
            distro.install(this, AppLog::add) { Desktop.progress = it }
        }
        if (!flavor.installed(this)) {
            set(Phase.Installing, "Instalando ${flavor.title}…")
            copyAsset(flavor.setup, root)
            val code = proot.shell(root, "bash /root/${flavor.setup}") { AppLog.add(it); Desktop.detail = it.take(80) }
            check(code == 0) { "La instalación falló (código $code). Revisa los detalles." }
        }
        val gpu = Gpu.usar()
        if (!gpu) {
            AppLog.add(">> Esta GPU no es Adreno (${Gpu.nombre()}): sin aceleración, el escritorio se dibujará con la CPU (más lento)")
        } else if (!File(root, "root/.gpu-done").exists()) {
            set(Phase.Installing, "Preparando la GPU…")
            copyAsset("gpu-setup.sh", root)
            val c = proot.shell(root, "bash /root/gpu-setup.sh") { AppLog.add(it); Desktop.detail = it.take(80) }
            if (c != 0) AppLog.add(">> No se pudo preparar la GPU (código $c): se dibujará con la CPU")
        }
        if (gpu && File(root, "root/.gpu-done").exists() && !File(root, "root/.turnip-2-done").exists()) {
            set(Phase.Installing, "Preparando la GPU…") // también llega a instalaciones ya hechas
            copyAsset("turnip-setup.sh", root)
            val c = proot.shell(root, "bash /root/turnip-setup.sh") { AppLog.add(it); Desktop.detail = it.take(80) }
            if (c != 0) AppLog.add(">> No se pudo descargar el driver de la GPU (código $c): se reintentará en el próximo arranque")
        }
        if (gpu && File(root, "root/.gpu-done").exists() && !File(root, "root/.gl-propio-3-done").exists()) {
            set(Phase.Installing, "Preparando la GPU…") // también llega a instalaciones ya hechas
            copyAsset("gl-setup.sh", root)
            val c = proot.shell(root, "bash /root/gl-setup.sh") { AppLog.add(it); Desktop.detail = it.take(80) }
            if (c != 0) AppLog.add(">> No se pudo descargar el OpenGL de la GPU (código $c): se reintentará en el próximo arranque")
        }
        if (!File(root, "root/.extras-2-done").exists()) { // también llega a instalaciones ya hechas
            set(Phase.Installing, "Instalando Firefox y el idioma…")
            copyAsset("extras.sh", root)
            val c = proot.shell(root, "bash /root/extras.sh") { AppLog.add(it); Desktop.detail = it.take(80) }
            if (c != 0) AppLog.add(">> No se pudo instalar Firefox (código $c): se reintentará en el próximo arranque")
        }
        if (!File(root, "root/.audio-1-done").exists()) { // sonido: PulseAudio (también en instalaciones ya hechas)
            set(Phase.Installing, "Instalando el sonido…")
            copyAsset("audio-setup.sh", root)
            val c = proot.shell(root, "bash /root/audio-setup.sh") { AppLog.add(it); Desktop.detail = it.take(80) }
            if (c != 0) AppLog.add(">> No se pudo instalar el sonido (código $c): se reintentará en el próximo arranque")
        }
        val hayWine = File(root, "root/.wine-1-done").exists()
        if (Rapido.wine && Rapido.aplicaWine(flavor) && !hayWine) {
            set(Phase.Installing, "Instalando Wine…")
            copyAsset("wine-lanzador.sh", root)
            copyAsset("wine-setup.sh", root)
            val c = proot.shell(root, "bash /root/wine-setup.sh") {
                val pct = Regex("""(\d+)\.\d%$""").find(it)?.run { groupValues[1].toInt() } // barra de curl -#
                Desktop.progress = pct?.div(100f)
                if (pct == null) AppLog.add(it)
                Desktop.detail = if (pct != null) "Descargando Wine: $pct %" else it.take(80)
            }
            Desktop.progress = null
            if (c != 0) AppLog.add(">> No se pudo instalar Wine (código $c): se reintentará en el próximo arranque")
        } else if (!Rapido.wine && hayWine) {
            set(Phase.Installing, "Quitando Wine…")
            copyAsset("wine-setup.sh", root)
            val c = proot.shell(root, "bash /root/wine-setup.sh quitar") { AppLog.add(it); Desktop.detail = it.take(80) }
            if (c != 0) AppLog.add(">> No se pudo quitar Wine (código $c): se reintentará en el próximo arranque")
        }
        // Modo rápido (XFCE sin PRoot, con el traductor): no necesita preparar nada
        var rapido = Rapido.activado && Rapido.aplica(flavor)
        set(Phase.Starting, "Arrancando ${flavor.title}…")
        copyAsset("start.sh", root)
        copyAsset("gpu-select.so", root)
        // GNOME en Wayland (experimental): sin servidor X; puente le pasa los cuadros a WaylandActivity
        Desktop.wayland = rapido && Rapido.wayland && Rapido.aplicaWayland(flavor) && gpu
        if (Desktop.wayland && !File(root, "root/.wayland-1-done").exists()) {
            set(Phase.Installing, "Preparando GNOME en Wayland…")
            copyAsset("wayland-setup.sh", root)
            val c = proot.shell(root, "bash /root/wayland-setup.sh") { AppLog.add(it); Desktop.detail = it.take(80) }
            check(c == 0) { "No se pudo preparar GNOME en Wayland (código $c). Revisa los detalles." }
            set(Phase.Starting, "Arrancando ${flavor.title}…")
        }
        if (Desktop.wayland) {
            copyAsset("sesion-wayland.sh", root)
            copyAsset("puente", root); File(root, "root/puente").setExecutable(true)
        }
        // Pantalla: servidor X integrado (termux-x11, GPU nativa). Si no arranca, modo compatible VNC.
        Desktop.x11 = !Desktop.wayland && runCatching { X11.start(this, root, File(filesDir, "x11.log")); X11.awaitReady(root) }
            .onFailure { AppLog.add("ERROR X11: $it") }.getOrDefault(false)
        if (!Desktop.wayland) AppLog.add(if (Desktop.x11) ">> Servidor X integrado listo" else ">> Servidor X no arrancó: modo compatible (VNC)")
        Desktop.password = (1..8).map { "abcdefghjkmnpqrstuvwxyz23456789".random(SecureRandom().asKotlinRandom()) }.joinToString("")
        File(root, "root/.vnc").mkdirs()
        File(root, "root/.vnc/pass.txt").writeText(Desktop.password + "\n")
        // Escritorio con la proporción de la pantalla en horizontal (900 px de alto): encaja sin bordes
        val dm = resources.displayMetrics
        val w = (900 * maxOf(dm.widthPixels, dm.heightPixels) / minOf(dm.widthPixels, dm.heightPixels)) and 1.inv()
        File(root, "root/.vnc/geometry").writeText("${w}x900")
        if (!Desktop.x11 && !Desktop.wayland) { // en VNC la GPU solo llega a apps 3D vía virgl (comando gpu)
            val virgl = runCatching { proot.startVirgl(root, File(filesDir, "virgl.log")) }.getOrDefault(false)
            AppLog.add(if (virgl) ">> GPU (virgl) lista" else ">> GPU no disponible: dibujo por CPU")
        }
        val pantalla = if (Desktop.wayland) "wayland" else if (Desktop.x11) "x11" else "vnc"
        // Hora de Ubuntu = la del teléfono: zona horaria y formato 12/24 h
        val tz = java.util.TimeZone.getDefault().id
        val reloj = if (android.text.format.DateFormat.is24HourFormat(this)) "24h" else "12h"
        val idioma = java.util.Locale.getDefault().let { "${it.language}_${it.country}" } // p. ej. es_US
        val ancho = if (Desktop.x11) X11.width(this) else w // ancho del escritorio: decide la escala de XFCE
        val onLine: (String) -> Unit = {
            AppLog.add(it)
            if (it == "READY") { set(Phase.Ready, "Escritorio en marcha"); Audio.iniciar(root) }
        }
        rapido = rapido && (Desktop.x11 || Desktop.wayland) // sin PRoot solo con el servidor X integrado o en Wayland
        var code = proot.shell(root,
            "bash /root/start.sh ${flavor.name.lowercase()} $pantalla $tz $reloj $idioma $ancho ${if (gpu) 1 else 0} ${if (rapido) 1 else 0}", onLine)
        // En modo rápido start.sh solo preparó el sistema (con PRoot): la sesión se lanza aquí, sin PRoot
        if (rapido && !stopped && code == 0 && Desktop.phase != Phase.Ready) {
            Rapido.preparar(this, root, proot)
            copyAsset("sesion-rapida.sh", root)
            // En Wayland, el monitor virtual con la resolución y la frecuencia máxima de la pantalla, en horizontal (sin
            // frecuencia mutter usa 60 Hz: en una pantalla de 120 GNOME se veía a la mitad)
            val pantalla = getSystemService(android.hardware.display.DisplayManager::class.java).getDisplay(android.view.Display.DEFAULT_DISPLAY)
            val real = android.util.DisplayMetrics().also { @Suppress("DEPRECATION") pantalla.getRealMetrics(it) }
            val tam = "${maxOf(real.widthPixels, real.heightPixels)}x${minOf(real.widthPixels, real.heightPixels)}@${pantalla.supportedModes.maxOf { it.refreshRate }.roundToInt()}"
            val p = Rapido.proceso(this, root, "TAM=$tam bash /root/sesion-rapida.sh").redirectErrorStream(true).start()
            p.inputStream.bufferedReader().forEachLine(onLine)
            code = p.waitFor()
        }
        if (stopped) return // lo detuvo el usuario
        check(Desktop.phase == Phase.Ready) { "El escritorio no arrancó (código $code). Revisa los detalles." }
        Desktop.phase = Phase.Idle // la sesión terminó sola (p. ej. cerrar sesión)
    }

    private fun copyAsset(name: String, root: File) =
        assets.open(name).use { i -> File(root, "root/$name").outputStream().use { i.copyTo(it) } }

    private fun notification(text: String): Notification {
        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(NotificationChannel("desktop", "Escritorio", NotificationManager.IMPORTANCE_LOW))
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        val stop = PendingIntent.getService(this, 1, Intent(this, DesktopService::class.java).setAction(ACTION_STOP), PendingIntent.FLAG_IMMUTABLE)
        return NotificationCompat.Builder(this, "desktop")
            .setSmallIcon(R.drawable.ic_stat_desktop)
            .setContentTitle("Ubuntu Móvil")
            .setContentText(text)
            .setContentIntent(open)
            .addAction(android.R.drawable.ic_menu_close_clear_cancel, "Detener", stop)
            .setOngoing(true)
            .build()
    }

    override fun onDestroy() {
        stopped = true
        Audio.detener()
        Desktop.killAll()
        // Sin escritorio, su pantalla no sirve: cerrarla en vez de dejarla en negro
        com.termux.x11.MainActivity.getInstances().toList().forEach { it.finish() }
        WaylandActivity.cerrar()
        if (Desktop.phase != Phase.Error) Desktop.phase = Phase.Idle
        Desktop.progress = null
        super.onDestroy()
    }
}
