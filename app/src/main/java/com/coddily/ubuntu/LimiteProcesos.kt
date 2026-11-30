package com.coddily.ubuntu

import android.content.Context
import android.os.Build
import android.provider.Settings

/**
 * Android 12 o superior cierra los procesos «fantasma» (los hijos de una app) cuando pasan de unos 32, y un
 * escritorio Linux usa muchos más: la sesión se cerraría sola sin dar explicaciones. El ajuste que lo evita
 * no se puede cambiar desde una app normal, pero sí se puede saber si está puesto.
 */
object LimiteProcesos {
    /** Solo pruebas (gancho de depuración): mostrar el aviso aunque el ajuste esté puesto. */
    @Volatile var forzarAviso = false

    /** ¿Hay que avisar al usuario? Android 11 o inferior no tiene el límite. */
    fun activo(ctx: Context): Boolean {
        if (forzarAviso) return true
        if (Build.VERSION.SDK_INT < 31) return false
        // El ajuste de desarrollador «Desactivar restricciones de procesos secundarios» (o el comando de adb
        // en Android 12 y 13) deja este valor en "false". Sin él, el sistema vigila los procesos.
        return Settings.Global.getString(ctx.contentResolver, "settings_enable_monitor_phantom_procs") != "false"
    }
}
