package com.coddily.ubuntu

import android.Manifest
import android.annotation.SuppressLint
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.pm.ActivityInfo
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import android.widget.Toast
import android.view.ViewGroup
import android.webkit.WebSettings
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.selection.toggleable
import androidx.compose.ui.semantics.Role
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import java.io.File
import kotlin.concurrent.thread

/** Registro compartido: pantalla + archivo files/setup.log (para leerlo por adb). */
object AppLog {
    var text by mutableStateOf("")
    private var file: File? = null
    fun init(dir: File) {
        file = File(dir, "setup.log").also { f ->
            // El archivo solo crecía: pasado 1 MB se queda con el final (lo reciente es lo que sirve para depurar)
            if (f.length() > 1_000_000) runCatching { f.writeText(f.readText().takeLast(200_000)) }
        }
    }
    @Synchronized fun add(line: String) {
        text = (text + line + "\n").takeLast(20000)
        file?.appendText("%tT %s\n".format(System.currentTimeMillis(), line)) // con hora: para medir tiempos
    }

    /**
     * Texto para pegar en un reporte de error: datos del teléfono y de la app, más el final del registro
     * (del archivo, que tiene todo con hora; lo que se ve en pantalla son solo las últimas líneas).
     * No lleva nada personal: sin números de serie, direcciones de red ni cuentas.
     */
    fun reporte(ctx: Context): String {
        val mem = android.app.ActivityManager.MemoryInfo()
        ctx.getSystemService(android.app.ActivityManager::class.java).getMemoryInfo(mem)
        val cabecera = buildString {
            appendLine("Ubuntu Móvil ${BuildConfig.VERSION_NAME}")
            appendLine("Teléfono: ${Build.MANUFACTURER} ${Build.MODEL}")
            appendLine("Android: ${Build.VERSION.RELEASE} (API ${Build.VERSION.SDK_INT})")
            if (Build.VERSION.SDK_INT >= 31) appendLine("Procesador: ${Build.SOC_MANUFACTURER} ${Build.SOC_MODEL}")
            appendLine("GPU: ${Gpu.nombre()} · " + if (Gpu.usar()) "aceleración activada" else "sin aceleración (CPU)")
            appendLine("GPU según el kernel: ${Gpu.crudo()}")
            appendLine("Memoria: ${mem.totalMem shr 20} MB · espacio libre: ${ctx.filesDir.usableSpace shr 30} GB")
            appendLine("Límite de procesos de Android: " + if (LimiteProcesos.activo(ctx)) "SIN quitar" else "quitado (o no aplica)")
            appendLine("Escritorio elegido: ${Desktop.flavor.title} · fase: ${Desktop.phase}")
            appendLine("Instalados: " + Flavor.entries.joinToString { "${it.title} ${if (it.installed(ctx)) "sí" else "no"}" })
        }
        val registro = runCatching { file?.readText()?.takeLast(60_000) }.getOrNull().orEmpty().ifBlank { text }
        return cabecera + hilos() + "---- registro (final) ----\n" + registro.ifBlank { "(registro vacío)" }
    }

    /**
     * En qué llamada está bloqueado cada hilo del compositor y del servidor X (/proc/<pid>/task/<tid>/syscall), sin
     * cargar nada en los procesos. Distingue un congelamiento: GNOME colgado esperando al servidor X tenía el hilo
     * principal en ppoll (llamada 73) con 1 descriptor (0x1). Ver docs/presentacion-sin-copias.md, tanda 7.
     */
    private fun hilos(): String = buildString {
        val vigilados = listOf("gnome-shell", "xfwm4", "kwin_x11", "XServerMain")
        for (p in File("/proc").listFiles { f -> f.name.all(Char::isDigit) }.orEmpty()) {
            val args = runCatching { File(p, "cmdline").readText().split('\u0000') }.getOrNull() ?: continue
            val nombre = vigilados.firstOrNull { v -> args.any { it.substringAfterLast('/') == v || it.endsWith(".$v") } } ?: continue
            val grupos = File(p, "task").listFiles().orEmpty().map { t ->
                fun leer(f: String) = runCatching { File(t, f).readText().trim() }.getOrNull()
                val c = leer("syscall")?.split(' ')
                val llamada = when (c?.firstOrNull()) { // números de llamada de arm64
                    null -> "sin permiso"
                    "98" -> "futex"
                    "73" -> "ppoll, ${c.getOrNull(2)?.removePrefix("0x")?.toLongOrNull(16)} descriptores"
                    "22" -> "epoll_wait"
                    "29" -> "ioctl"
                    else -> c.take(4).joinToString(" ")
                }
                (if (t.name == p.name) "PRINCIPAL " else "") + "${leer("comm")} | $llamada | ${leer("wchan")}"
            }.groupingBy { it }.eachCount()
            appendLine("== $nombre (${p.name})")
            grupos.entries.sortedByDescending { it.value }.forEach { (hilo, n) -> appendLine("$n× $hilo") }
        }
        if (isNotEmpty()) insert(0, "---- hilos (llamada al sistema y argumentos) ----\n")
    }
}

private val Orange = Color(0xFFE95420)
private val Green = Color(0xFF4CAF50)
private val Red = Color(0xFFEF5350)
private val Scheme = darkColorScheme(
    primary = Orange, onPrimary = Color.White,
    background = Color(0xFF17171B), surface = Color(0xFF17171B),
    surfaceVariant = Color(0xFF26262C), onSurfaceVariant = Color(0xFFB9B9C3),
    outline = Color(0xFF4A4A55),
)

class MainActivity : ComponentActivity() {
    private val askNotif = registerForActivityResult(ActivityResultContracts.RequestPermission()) { start() }

    private fun start() = Desktop.start(this)

    private fun startAsking() {
        if (Build.VERSION.SDK_INT >= 33) askNotif.launch(Manifest.permission.POST_NOTIFICATIONS) else start()
    }

    /** ¿Falta quitar el límite de procesos de Android? Se vuelve a mirar al volver a la app (tras cambiar el ajuste). */
    private var avisoProcesos by mutableStateOf(false)

    override fun onResume() {
        super.onResume()
        avisoProcesos = LimiteProcesos.activo(this)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        AppLog.init(filesDir)
        if (Desktop.phase == Phase.Idle) // no cambiar de escritorio con uno en marcha
            Desktop.flavor = runCatching { Flavor.valueOf(prefs.getString("flavor", null)!!) }.getOrDefault(Flavor.Xfce)
        rapido = prefs.getBoolean("rapido", false); Rapido.activado = rapido
        wayland = prefs.getBoolean("wayland", false); Rapido.wayland = wayland
        wine = prefs.getBoolean("wine", false); Rapido.wine = wine
        debugHook(intent)
        addOnNewIntentListener { debugHook(it) } // también con la app ya abierta
        setContent {
            MaterialTheme(colorScheme = Scheme) { Surface(Modifier.fillMaxSize()) {
                var viewer by remember { mutableStateOf(false) }
                // Wayland: WaylandActivity. Servidor X integrado: su propia pantalla (termux-x11). VNC: nuestro visor web.
                val open = {
                    if (Desktop.wayland) startActivity(Intent(this, WaylandActivity::class.java))
                    else if (Desktop.x11) X11.show(this) else viewer = true
                }
                // Solo justo después de Iniciar: al volver a la app se queda aquí (Abrir / Detener)
                LaunchedEffect(Desktop.phase) {
                    if (Desktop.phase == Phase.Ready && Desktop.openWhenReady) { Desktop.openWhenReady = false; open() }
                }
                if (viewer && Desktop.phase == Phase.Ready) Viewer(onClose = { viewer = false })
                else Home(
                    onPrimary = { if (Desktop.phase == Phase.Ready) open() else startAsking() },
                    onStop = { Desktop.stop(this) },
                )
            } }
        }
    }

    /** Gancho de pruebas (solo debug): adb shell am start ... --es flavor Gnome --es do start | --es sh "cmd" */
    private fun debugHook(intent: android.content.Intent) {
        if (!BuildConfig.DEBUG) return
        intent.getStringExtra("flavor")?.let { choose(Flavor.valueOf(it)) }
        if (intent.getBooleanExtra("reporte", false)) // escribe el reporte de «Copiar registro» a files/reporte.txt
            File(filesDir, "reporte.txt").writeText(AppLog.reporte(this))
        if (intent.hasExtra("rapido")) elegirRapido(intent.getBooleanExtra("rapido", false)) // modo rápido sin tocar la UI
        if (intent.hasExtra("cpu")) Gpu.forzarCpu = intent.getBooleanExtra("cpu", false) // probar el modo sin GPU
        if (intent.hasExtra("limite")) { // probar el aviso del límite de procesos
            LimiteProcesos.forzarAviso = intent.getBooleanExtra("limite", false)
            avisoProcesos = LimiteProcesos.activo(this)
        }
        if (intent.hasExtra("wayland")) elegirWayland(intent.getBooleanExtra("wayland", false)) // GNOME en Wayland sin tocar la UI
        if (intent.hasExtra("wine")) elegirWine(intent.getBooleanExtra("wine", false)) // programas de Windows sin tocar la UI
        if (intent.getBooleanExtra("abrir", false)) // la pantalla del escritorio en marcha (Wayland o X11)
            if (Desktop.wayland) startActivity(Intent(this, WaylandActivity::class.java)) else X11.show(this)
        if (intent.getStringExtra("do") == "start") start()
        intent.getStringExtra("host")?.let { cmd -> // comando del lado Android, como la app
            thread {
                AppLog.add("# $cmd")
                val pb = ProcessBuilder("/system/bin/sh", "-c", cmd).redirectErrorStream(true)
                pb.environment()["TMPDIR"] = File(Desktop.flavor.distro.dir(this), "tmp").path
                val p = pb.start()
                p.inputStream.bufferedReader().forEachLine(AppLog::add)
                AppLog.add("[host exit ${p.waitFor()}]")
            }
        }
        intent.getStringExtra("sh")?.let { script ->
            thread {
                AppLog.add("$ $script")
                val code = Proot(this).shell(Desktop.flavor.distro.dir(this), script, AppLog::add)
                AppLog.add("[exit $code]")
            }
        }
    }

    private val prefs by lazy { getSharedPreferences("app", MODE_PRIVATE) }

    /** Empezar de cero: borra el sistema; la próxima vez se reinstala. Con el escritorio parado. */
    private fun wipe(d: Distro) {
        Desktop.phase = Phase.Wiping; Desktop.detail = "Borrando ${d.title}…"; Desktop.progress = null
        thread {
            AppLog.add(">> Borrando ${d.title} para empezar de cero")
            Desktop.killAll() // por si quedó algún proceso usando sus archivos
            runCatching { Rootfs.wipe(d.dir(this)) }.onFailure { AppLog.add("ERROR al borrar: $it") }
            AppLog.add(if (d.dir(this).exists()) ">> Quedaron archivos sin borrar; reintenta" else ">> ${d.title} borrado")
            Desktop.phase = Phase.Idle; Desktop.detail = ""
        }
    }

    private fun choose(f: Flavor) {
        Desktop.flavor = f
        prefs.edit().putString("flavor", f.name).apply()
    }

    /** Modo rápido (experimental): ver [Rapido]. Se aplica al próximo arranque del escritorio. */
    private var rapido by mutableStateOf(false)
    private fun elegirRapido(on: Boolean) {
        rapido = on; Rapido.activado = on
        prefs.edit().putBoolean("rapido", on).apply()
    }

    /** GNOME en Wayland (experimental): ver [Rapido.wayland]. Se aplica al próximo arranque del escritorio. */
    private var wayland by mutableStateOf(false)
    private fun elegirWayland(on: Boolean) {
        wayland = on; Rapido.wayland = on
        prefs.edit().putBoolean("wayland", on).apply()
    }

    /** Programas de Windows (experimental): ver [Rapido.wine]. Se instala o se quita en el próximo arranque del escritorio. */
    private var wine by mutableStateOf(false)
    private fun elegirWine(on: Boolean) {
        wine = on; Rapido.wine = on
        prefs.edit().putBoolean("wine", on).apply()
    }

    @Composable
    private fun Home(onPrimary: () -> Unit, onStop: () -> Unit) {
        val phase = Desktop.phase
        val busy = phase.busy
        val installed = remember(phase, Desktop.flavor) { Desktop.flavor.installed(this) }
        val distro = Desktop.flavor.distro
        val distroInstalled = remember(phase, Desktop.flavor) { distro.installed(this) }
        var details by remember { mutableStateOf(false) }
        var confirmWipe by remember { mutableStateOf(false) }

        Column(
            Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background)
                .systemBarsPadding().verticalScroll(rememberScrollState()).padding(20.dp),
        ) {
            Spacer(Modifier.height(24.dp))
            Text("Ubuntu Móvil", style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.Bold)
            Text("Un escritorio Linux completo en tu teléfono",
                style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.onSurfaceVariant)
            Spacer(Modifier.height(28.dp))

            StatusCard(phase, installed)
            Spacer(Modifier.height(8.dp))
            Text(
                if (Gpu.usar()) "GPU: ${Gpu.nombre()} · aceleración activada"
                else "GPU: ${Gpu.nombre()} · sin aceleración, se dibuja con la CPU (más lento)",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.padding(horizontal = 4.dp),
            )
            Spacer(Modifier.height(16.dp))

            if (avisoProcesos) {
                AvisoProcesos()
                Spacer(Modifier.height(20.dp))
            }

            if (!busy && phase != Phase.Ready) {
                Text("Escritorio", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                Spacer(Modifier.height(8.dp))
                Column(Modifier.selectableGroup(), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Flavor.entries.forEach { FlavorOption(it) }
                }
                if (Rapido.aplica(Desktop.flavor)) {
                    Spacer(Modifier.height(10.dp))
                    RapidoOption()
                    if (rapido && Rapido.aplicaWayland(Desktop.flavor)) {
                        Spacer(Modifier.height(10.dp))
                        WaylandOption()
                    }
                    if (rapido && Rapido.aplicaWine(Desktop.flavor)) {
                        Spacer(Modifier.height(10.dp))
                        WineOption()
                    }
                }
                Spacer(Modifier.height(20.dp))
            }

            Button(
                onClick = onPrimary,
                enabled = !busy,
                modifier = Modifier.fillMaxWidth().height(56.dp),
                shape = RoundedCornerShape(16.dp),
            ) {
                Text(when {
                    phase == Phase.Ready -> "Abrir escritorio"
                    busy -> "Trabajando…"
                    phase == Phase.Error -> "Reintentar"
                    installed -> "Iniciar escritorio"
                    else -> "Instalar y empezar"
                }, style = MaterialTheme.typography.titleMedium)
            }
            if ((busy && phase != Phase.Wiping) || phase == Phase.Ready) {
                Spacer(Modifier.height(10.dp))
                OutlinedButton(onClick = onStop, modifier = Modifier.fillMaxWidth().height(52.dp),
                    shape = RoundedCornerShape(16.dp)) { Text("Detener") }
            }
            if (!busy && phase != Phase.Ready && distroInstalled) {
                Spacer(Modifier.height(4.dp))
                TextButton(onClick = { confirmWipe = true }, modifier = Modifier.fillMaxWidth()) {
                    Text("Empezar de cero (borrar ${distro.title})", color = Red)
                }
            }
            if (confirmWipe) AlertDialog(
                onDismissRequest = { confirmWipe = false },
                title = { Text("¿Borrar ${distro.title}?") },
                text = {
                    Text("Se borra todo ${distro.title}: los programas instalados y los archivos que guardaste dentro. " +
                        "No se puede deshacer. La próxima vez que lo inicies se descargará e instalará de nuevo." +
                        if (distro == Distro.Ubuntu) "\n\nAfecta a Ubuntu XFCE y Ubuntu GNOME, que comparten sistema." else "")
                },
                confirmButton = { TextButton(onClick = { confirmWipe = false; wipe(distro) }) { Text("Borrar", color = Red) } },
                dismissButton = { TextButton(onClick = { confirmWipe = false }) { Text("Cancelar") } },
            )

            if (!installed) {
                Spacer(Modifier.height(20.dp))
                Tip("La primera vez se descarga e instala ${Desktop.flavor.title}: varios cientos de MB, " +
                    "de 5 a 20 minutos. Usa Wi‑Fi. Puedes salir de la app: seguirá trabajando en segundo plano.")
            } else if (phase == Phase.Ready) {
                Spacer(Modifier.height(20.dp))
                Tip(if (Desktop.wayland)
                    "En el escritorio: GNOME recibe los toques como una pantalla táctil. El botón ⌨ abre el teclado " +
                        "(se mueve arrastrando ⠿). «Atrás» lo oculta y, sin teclado, vuelve aquí; para apagar Ubuntu, «Detener»."
                else if (Desktop.x11)
                    "En el escritorio: toca para hacer clic y mantén pulsado para el clic derecho. «Atrás» abre el teclado " +
                        "y deslizar tres dedos hacia abajo muestra la barra de teclas (Esc, Ctrl, Alt…). " +
                        "Para volver aquí usa el botón de inicio o recientes; para apagar Ubuntu, «Detener» aquí o en la notificación."
                else
                    "En el escritorio: toca para hacer clic y mantén pulsado para el clic derecho. " +
                        "El teclado se abre desde el panel lateral izquierdo. Usa «atrás» para volver aquí.")
            }

            Spacer(Modifier.height(24.dp))
            Row(verticalAlignment = Alignment.CenterVertically) {
                TextButton(onClick = { details = !details }) {
                    Text(if (details) "Ocultar detalles técnicos" else "Ver detalles técnicos")
                }
                Spacer(Modifier.weight(1f))
                TextButton(onClick = ::copiarRegistro) { Text("Copiar registro") }
            }
            AnimatedVisibility(details) {
                Surface(color = Color(0xFF0E0E11), shape = RoundedCornerShape(12.dp),
                    modifier = Modifier.fillMaxWidth().heightIn(max = 360.dp)) {
                    val scroll = rememberScrollState()
                    LaunchedEffect(AppLog.text) { scroll.scrollTo(scroll.maxValue) }
                    Text(AppLog.text.ifEmpty { "Sin actividad todavía." },
                        fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodySmall,
                        color = Color(0xFFC8C8D0), modifier = Modifier.verticalScroll(scroll).padding(12.dp))
                }
            }
        }
    }

    @Composable
    private fun StatusCard(phase: Phase, installed: Boolean) {
        val (title, color) = when (phase) {
            Phase.Idle -> (if (installed) "Listo para usar" else "Aún no instalado") to MaterialTheme.colorScheme.outline
            Phase.Downloading -> "Descargando ${Desktop.flavor.distro.title}" to Orange
            Phase.Installing -> "Instalando el escritorio" to Orange
            Phase.Starting -> "Arrancando" to Orange
            Phase.Wiping -> "Borrando" to Red
            Phase.Ready -> "En marcha" to Green
            Phase.Error -> "Algo salió mal" to Red
        }
        val detail = when (phase) {
            Phase.Idle -> if (installed) "Pulsa «Iniciar escritorio» para entrar." else "Pulsa «Instalar y empezar»."
            Phase.Downloading -> Desktop.progress?.let { "${(it * 100).toInt()} % completado" } ?: Desktop.detail
            else -> Desktop.detail
        }
        Surface(color = MaterialTheme.colorScheme.surfaceVariant, shape = RoundedCornerShape(20.dp),
            modifier = Modifier.fillMaxWidth()) {
            Column(Modifier.padding(20.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(12.dp).background(color, CircleShape))
                    Spacer(Modifier.width(12.dp))
                    Text(title, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.SemiBold)
                }
                Spacer(Modifier.height(8.dp))
                Text(detail, style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 2)
                if (phase.busy) {
                    Spacer(Modifier.height(16.dp))
                    val p = Desktop.progress
                    if (p != null) LinearProgressIndicator(progress = { p }, modifier = Modifier.fillMaxWidth())
                    else LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
                }
            }
        }
    }

    @Composable
    private fun FlavorOption(f: Flavor) {
        val selected = Desktop.flavor == f
        val installed = remember(f, Desktop.phase) { f.installed(this) }
        Surface(
            color = MaterialTheme.colorScheme.surfaceVariant,
            shape = RoundedCornerShape(16.dp),
            border = BorderStroke(2.dp, if (selected) Orange else Color.Transparent),
            modifier = Modifier.fillMaxWidth()
                .selectable(selected = selected, role = Role.RadioButton, onClick = { choose(f) }),
        ) {
            Row(Modifier.padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                RadioButton(selected = selected, onClick = null)
                Spacer(Modifier.width(12.dp))
                Column {
                    Text(f.title + if (installed) "  ·  instalado" else "",
                        style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                    Text(f.blurb, style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
            }
        }
    }

    @Composable
    private fun RapidoOption() {
        Surface(
            color = MaterialTheme.colorScheme.surfaceVariant,
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
                .toggleable(value = rapido, role = Role.Switch, onValueChange = ::elegirRapido),
        ) {
            Row(Modifier.padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("Modo rápido (experimental)", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                    Text("El escritorio corre sin PRoot: programas, terminal y compilar van de 2 a 5 veces más rápido. " +
                        "Si algo falla, desactívalo.",
                        style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
                Spacer(Modifier.width(12.dp))
                Switch(checked = rapido, onCheckedChange = null)
            }
        }
    }

    @Composable
    private fun WaylandOption() {
        Surface(
            color = MaterialTheme.colorScheme.surfaceVariant,
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
                .toggleable(value = wayland, role = Role.Switch, onValueChange = ::elegirWayland),
        ) {
            Row(Modifier.padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("GNOME en Wayland (experimental)", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                    Text("Sin servidor X: GNOME y sus apps dibujan directo con la GPU. " +
                        "Las apps solo de X11 abren por Xwayland, también con la GPU.",
                        style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
                Spacer(Modifier.width(12.dp))
                Switch(checked = wayland, onCheckedChange = null)
            }
        }
    }

    @Composable
    private fun WineOption() {
        Surface(
            color = MaterialTheme.colorScheme.surfaceVariant,
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
                .toggleable(value = wine, role = Role.Switch, onValueChange = ::elegirWine),
        ) {
            Row(Modifier.padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("Programas de Windows (experimental)", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                    Text("Abre archivos .exe y juegos con Wine y la GPU. Al iniciar se descargan unos 310 MB y ocupa unos 2 GB. " +
                        "Si lo desactivas se quita Wine, pero no tus programas.",
                        style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
                Spacer(Modifier.width(12.dp))
                Switch(checked = wine, onCheckedChange = null)
            }
        }
    }

    @Composable
    private fun Tip(text: String) {
        Surface(color = Orange.copy(alpha = 0.10f), contentColor = MaterialTheme.colorScheme.onSurface,
            shape = RoundedCornerShape(16.dp), modifier = Modifier.fillMaxWidth()) {
            Text(text, Modifier.padding(16.dp), style = MaterialTheme.typography.bodyMedium)
        }
    }

    /** Falta quitar el límite de procesos de Android: sin eso la sesión se cierra sola. */
    @Composable
    private fun AvisoProcesos() {
        Surface(color = Orange.copy(alpha = 0.16f), contentColor = MaterialTheme.colorScheme.onSurface,
            shape = RoundedCornerShape(16.dp), border = BorderStroke(1.dp, Orange), modifier = Modifier.fillMaxWidth()) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text("Falta un ajuste de Android", style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                Text("Android cierra los procesos que crea una app cuando pasan de unos 32, y un escritorio Linux usa " +
                    "muchos más: la sesión se cerraría sola. Hay que quitar ese límite, una sola vez.",
                    style = MaterialTheme.typography.bodyMedium)
                if (Build.VERSION.SDK_INT >= 34) {
                    Text("Ajustes → Opciones de desarrollador → «Desactivar restricciones de procesos secundarios».",
                        style = MaterialTheme.typography.bodyMedium)
                    Button(onClick = ::abrirOpcionesDeDesarrollador, shape = RoundedCornerShape(12.dp)) {
                        Text("Abrir opciones de desarrollador")
                    }
                    Text("¿No ves ese menú? En Ajustes → Acerca del teléfono → Información de software, toca 7 veces " +
                        "«Número de compilación».", style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant)
                } else {
                    Text("En tu versión de Android solo se puede cambiar desde un PC, con el teléfono conectado por USB " +
                        "y la depuración USB activada (adb):", style = MaterialTheme.typography.bodyMedium)
                    Surface(color = Color(0xFF0E0E11), shape = RoundedCornerShape(10.dp), modifier = Modifier.fillMaxWidth()) {
                        Text("adb shell device_config put activity_manager max_phantom_processes 2147483647\n" +
                            "adb shell settings put global settings_enable_monitor_phantom_procs false",
                            Modifier.padding(10.dp), fontFamily = FontFamily.Monospace,
                            style = MaterialTheme.typography.bodySmall, color = Color(0xFFC8C8D0))
                    }
                }
                Text("Al volver aquí, este aviso desaparece solo.", style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
        }
    }

    /** Copia el reporte (datos del teléfono + registro) para pegarlo en un mensaje. */
    private fun copiarRegistro() {
        val reporte = AppLog.reporte(this)
        getSystemService(ClipboardManager::class.java).setPrimaryClip(ClipData.newPlainText("Registro de Ubuntu Móvil", reporte))
        // Android 13 o superior ya muestra su propia confirmación al copiar; antes no
        if (Build.VERSION.SDK_INT < 33) Toast.makeText(this, "Registro copiado", Toast.LENGTH_SHORT).show()
    }

    private fun abrirOpcionesDeDesarrollador() {
        runCatching { startActivity(Intent(Settings.ACTION_APPLICATION_DEVELOPMENT_SETTINGS)) }.onFailure {
            Toast.makeText(this, "Activa primero las opciones de desarrollador (toca 7 veces «Número de compilación»)",
                Toast.LENGTH_LONG).show()
        }
    }

    @SuppressLint("SetJavaScriptEnabled")
    @Composable
    private fun Viewer(onClose: () -> Unit) {
        BackHandler(onBack = onClose)
        val view = LocalView.current
        DisposableEffect(Unit) { // pantalla completa mientras se ve el escritorio
            val c = WindowCompat.getInsetsController(window, view)
            c.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            c.hide(WindowInsetsCompat.Type.systemBars())
            requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE // el escritorio es apaisado
            onDispose {
                c.show(WindowInsetsCompat.Type.systemBars())
                requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
            }
        }
        AndroidView(
            factory = {
                WebView(it).apply {
                    // Sin esto AndroidView usa WRAP_CONTENT y la página mide 0 de alto (height:100% = 0)
                    layoutParams = ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
                    settings.javaScriptEnabled = true
                    settings.domStorageEnabled = true
                    settings.cacheMode = WebSettings.LOAD_NO_CACHE // servidor local: siempre el noVNC parcheado

                    webViewClient = object : WebViewClient() {
                        // Pestaña de noVNC a la derecha: a la izquierda tapa el dock de Ubuntu (solo recarga la 1.ª vez)
                        override fun onPageFinished(view: WebView, url: String) = view.evaluateJavascript(
                            "if (localStorage.getItem('controlbar_pos') !== 'right') {" +
                                " localStorage.setItem('controlbar_pos', 'right'); location.reload(); }", null)
                    }
                    setBackgroundColor(android.graphics.Color.BLACK)
                    loadUrl(Desktop.url())
                }
            },
            modifier = Modifier.fillMaxSize().background(Color.Black),
        )
    }
}
