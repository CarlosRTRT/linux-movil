package com.coddily.ubuntu

import android.app.Activity
import android.graphics.Rect
import android.graphics.drawable.GradientDrawable
import android.hardware.display.DisplayManager
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.FrameLayout
import android.widget.TextView
import android.os.Bundle
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import java.io.File

/**
 * GNOME en Wayland (experimental): mutter sin pantalla, mostrado sin servidor X. Dentro de Ubuntu corre
 * puente (build-support/wayland/puente.c, lo lanza sesion-wayland.sh); aquí libvista.so recibe sus cuadros y le
 * devuelve toques y teclas. La abre MainActivity cuando el escritorio arrancó en Wayland ([Desktop.wayland]).
 * Teclado en pantalla ([Teclado]): flota encima de la vista, que conserva su tamaño; lo abre el botón ⌨.
 * Atrás oculta el teclado o, si no está, cierra la vista; GNOME sigue en marcha.
 */
class WaylandActivity : Activity() {
    private lateinit var vista: SurfaceView
    private lateinit var teclado: Teclado
    private lateinit var boton: TextView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        actual = java.lang.ref.WeakReference(this)
        vista = SurfaceView(this)
        teclado = Teclado(this, { sym, baja -> nativeEvento(TECLA, sym, if (baja) 1f else 0f, 0f) }, { muestraTeclado(false) })
        boton = TextView(this).apply {
            text = "⌨"; textSize = 20f; gravity = Gravity.CENTER; setTextColor(0xFFFFFFFF.toInt()); alpha = 0.7f
            background = GradientDrawable().apply { shape = GradientDrawable.OVAL; setColor(0x99202124.toInt()) }
            contentDescription = "Teclado"
            setOnClickListener { muestraTeclado(!teclado.isShown) }
        }
        val dp = resources.displayMetrics.density
        // 44 % del lado largo de la pantalla, centrado abajo (se puede arrastrar por ⠿)
        val ancho = maxOf(resources.displayMetrics.widthPixels, resources.displayMetrics.heightPixels) * 44 / 100
        setContentView(FrameLayout(this).apply {
            addView(vista)
            addView(teclado, FrameLayout.LayoutParams(minOf(ancho, resources.displayMetrics.widthPixels), WRAP_CONTENT, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply { bottomMargin = (8 * dp).toInt() })
            addView(boton, FrameLayout.LayoutParams((40 * dp).toInt(), (40 * dp).toInt(), Gravity.BOTTOM or Gravity.END).apply { setMargins(0, 0, (8 * dp).toInt(), (8 * dp).toInt()) })
        })
        muestraTeclado(false)
        WindowCompat.getInsetsController(window, vista).apply {
            hide(WindowInsetsCompat.Type.systemBars())
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
        vista.holder.addCallback(object : SurfaceHolder.Callback {
            override fun surfaceCreated(h: SurfaceHolder) = nativeSuperficie(h.surface)
            override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, alto: Int) = nativeSuperficie(h.surface)
            override fun surfaceDestroyed(h: SurfaceHolder) = nativeSuperficie(null)
        })
        vista.isFocusable = true
        vista.requestFocus()
        nativeIniciar(File(filesDir, "rootfs/tmp/vista.sock").path)
        // mutter pone su reloj de cuadros en fase con la pantalla (ver vista.c): necesita su frecuencia, que cambia
        frecuencia()
        getSystemService(DisplayManager::class.java).registerDisplayListener(pantalla, null)
    }

    @Suppress("DEPRECATION") private fun frecuencia() = nativeFrecuencia(windowManager.defaultDisplay.refreshRate)
    private val pantalla = object : DisplayManager.DisplayListener {
        override fun onDisplayAdded(id: Int) {}
        override fun onDisplayRemoved(id: Int) {}
        override fun onDisplayChanged(id: Int) = frecuencia()
    }

    override fun onDestroy() {
        getSystemService(DisplayManager::class.java).unregisterDisplayListener(pantalla)
        super.onDestroy()
    }

    /** Coordenadas de la vista -> píxeles del monitor virtual (el cuadro se estira a toda la vista). */
    private fun mx(x: Float): Float { val t = nativeTamano(); return x * (t ushr 16) / vista.width }
    private fun my(y: Float): Float { val t = nativeTamano(); return y * (t and 0xffff) / vista.height }

    private fun muestraTeclado(si: Boolean) { teclado.visibility = if (si) View.VISIBLE else View.GONE; boton.alpha = if (si) 1f else 0.7f }

    /** ¿El toque empezó sobre el teclado o su botón? Entonces todo ese gesto es de ellos, no de GNOME. */
    private var gestoNuestro = false
    private fun sobre(v: View, e: MotionEvent) = v.isShown && Rect().also { v.getGlobalVisibleRect(it) }.contains(e.rawX.toInt(), e.rawY.toInt())

    override fun dispatchTouchEvent(e: MotionEvent): Boolean {
        if (e.actionMasked == MotionEvent.ACTION_DOWN) gestoNuestro = sobre(teclado, e) || sobre(boton, e)
        if (gestoNuestro) return super.dispatchTouchEvent(e)
        if (nativeTamano() == 0) return true
        if (e.isFromSource(android.view.InputDevice.SOURCE_MOUSE)) return raton(e)
        val i = e.actionIndex
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                if (e.actionMasked == MotionEvent.ACTION_DOWN)
                    nativeMarca(if (android.os.Build.VERSION.SDK_INT >= 34) e.eventTimeNanos else e.eventTime * 1_000_000)
                nativeEvento(TOQUE_BAJA, e.getPointerId(i), mx(e.getX(i)), my(e.getY(i)))
            }
            MotionEvent.ACTION_MOVE -> for (p in 0 until e.pointerCount)
                nativeEvento(TOQUE_MUEVE, e.getPointerId(p), mx(e.getX(p)), my(e.getY(p)))
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> nativeEvento(TOQUE_SUBE, e.getPointerId(i), 0f, 0f)
            MotionEvent.ACTION_CANCEL -> for (p in 0 until e.pointerCount) nativeEvento(TOQUE_SUBE, e.getPointerId(p), 0f, 0f)
        }
        return true
    }

    // Ratón (DeX, Bluetooth): movimiento, botones y rueda
    private var botones = 0
    private fun raton(e: MotionEvent): Boolean {
        if (nativeTamano() == 0) return true
        nativeEvento(PUNTERO, 0, mx(e.x), my(e.y))
        val b = e.buttonState
        for ((android, evdev) in listOf(MotionEvent.BUTTON_PRIMARY to 0x110, MotionEvent.BUTTON_SECONDARY to 0x111,
                                        MotionEvent.BUTTON_TERTIARY to 0x112)) {
            if ((b and android) != (botones and android)) nativeEvento(BOTON, evdev, if (b and android != 0) 1f else 0f, 0f)
        }
        botones = b
        if (e.actionMasked == MotionEvent.ACTION_SCROLL) {
            val v = e.getAxisValue(MotionEvent.AXIS_VSCROLL)
            if (v != 0f) nativeEvento(RUEDA, 0, if (v > 0) -1f else 1f, 0f)
        }
        return true
    }
    override fun dispatchGenericMotionEvent(e: MotionEvent) =
        if (e.isFromSource(android.view.InputDevice.SOURCE_MOUSE)) raton(e) else super.dispatchGenericMotionEvent(e)

    override fun dispatchKeyEvent(e: KeyEvent): Boolean {
        if (e.keyCode == KeyEvent.KEYCODE_BACK && teclado.isShown) { if (e.action == KeyEvent.ACTION_UP) muestraTeclado(false); return true }
        if (e.keyCode == KeyEvent.KEYCODE_BACK) return super.dispatchKeyEvent(e)
        val sym = ESPECIALES[e.keyCode] ?: e.getUnicodeChar(0).let { c ->
            if (c == 0) return super.dispatchKeyEvent(e) else Teclado.keysym(c.toChar()) }
        when (e.action) {
            KeyEvent.ACTION_DOWN -> nativeEvento(TECLA, sym, 1f, 0f)
            KeyEvent.ACTION_UP -> nativeEvento(TECLA, sym, 0f, 0f)
        }
        return true
    }

    companion object {
        init { System.loadLibrary("vista") }
        private var actual: java.lang.ref.WeakReference<WaylandActivity>? = null
        /** El escritorio se detuvo: sin él la pantalla no sirve (ver DesktopService.onDestroy). */
        fun cerrar() { actual?.get()?.let { a -> a.runOnUiThread { a.finish() } } }
        // Mismos números que build-support/wayland/vista.h
        const val TOQUE_BAJA = 2; const val TOQUE_MUEVE = 3; const val TOQUE_SUBE = 4; const val TECLA = 5
        const val PUNTERO = 6; const val BOTON = 7; const val RUEDA = 8
        /** Teclas sin carácter -> keysym de X */
        val ESPECIALES = mapOf(
            KeyEvent.KEYCODE_ENTER to 0xff0d, KeyEvent.KEYCODE_DEL to 0xff08, KeyEvent.KEYCODE_FORWARD_DEL to 0xffff,
            KeyEvent.KEYCODE_TAB to 0xff09, KeyEvent.KEYCODE_ESCAPE to 0xff1b, KeyEvent.KEYCODE_DPAD_LEFT to 0xff51,
            KeyEvent.KEYCODE_DPAD_UP to 0xff52, KeyEvent.KEYCODE_DPAD_RIGHT to 0xff53, KeyEvent.KEYCODE_DPAD_DOWN to 0xff54,
            KeyEvent.KEYCODE_MOVE_HOME to 0xff50, KeyEvent.KEYCODE_MOVE_END to 0xff57, KeyEvent.KEYCODE_PAGE_UP to 0xff55,
            KeyEvent.KEYCODE_PAGE_DOWN to 0xff56, KeyEvent.KEYCODE_SHIFT_LEFT to 0xffe1, KeyEvent.KEYCODE_SHIFT_RIGHT to 0xffe2,
            KeyEvent.KEYCODE_CTRL_LEFT to 0xffe3, KeyEvent.KEYCODE_CTRL_RIGHT to 0xffe4, KeyEvent.KEYCODE_ALT_LEFT to 0xffe9,
            KeyEvent.KEYCODE_ALT_RIGHT to 0xffea, KeyEvent.KEYCODE_META_LEFT to 0xffeb, KeyEvent.KEYCODE_META_RIGHT to 0xffec,
            KeyEvent.KEYCODE_SPACE to 0x20,
        )
        @JvmStatic external fun nativeIniciar(ruta: String)
        @JvmStatic external fun nativeSuperficie(s: android.view.Surface?)
        @JvmStatic external fun nativeTamano(): Int
        @JvmStatic external fun nativeEvento(tipo: Int, a: Int, x: Float, y: Float)
        @JvmStatic external fun nativeMarca(t: Long)
        @JvmStatic external fun nativeFrecuencia(hz: Float)
    }
}
