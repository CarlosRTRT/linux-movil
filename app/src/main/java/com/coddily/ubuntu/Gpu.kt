package com.coddily.ubuntu

import java.io.File

/**
 * La aceleración por GPU de esta app usa el driver de Mesa para Adreno (KGSL, de Qualcomm). En otro
 * teléfono (Mali, PowerVR, Xclipse…) ese driver no existe: se instala Mesa normal y el escritorio
 * se dibuja con la CPU (llvmpipe), más lento pero sin fallar.
 */
object Gpu {
    /** Solo pruebas (gancho de depuración): hacer como si la GPU no fuera Adreno. */
    @Volatile var forzarCpu = false

    private val modelo: String? by lazy {
        runCatching { File("/sys/class/kgsl/kgsl-3d0/gpu_model").readText().trim() }.getOrNull()?.takeIf { it.isNotEmpty() }
    }

    /** ¿Tiene el teléfono una GPU Adreno? El archivo del modelo puede no ser legible: basta con el nodo de KGSL. */
    val adreno: Boolean by lazy { modelo?.startsWith("Adreno", ignoreCase = true) == true || File("/dev/kgsl-3d0").exists() }

    /** ¿Usará esta sesión la GPU? */
    fun usar() = adreno && !forzarCpu

    /** El nombre tal cual lo da el kernel (puede diferir del comercial: una «Adreno 644» se anuncia como A662). */
    fun crudo(): String = modelo ?: if (adreno) "ilegible (se detecta por /dev/kgsl-3d0)" else "sin KGSL"

    /** Texto corto para la pantalla principal, p. ej. «Adreno 740». */
    fun nombre(): String {
        if (!adreno) return "no es Adreno"
        val numero = modelo?.let { Regex("Adreno\\D*(\\d+)", RegexOption.IGNORE_CASE).find(it)?.groupValues?.get(1) }
        return if (numero != null) "Adreno $numero" else "Adreno"
    }
}
