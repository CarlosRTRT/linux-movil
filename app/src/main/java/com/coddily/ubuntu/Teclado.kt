package com.coddily.ubuntu

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.drawable.GradientDrawable
import android.view.Gravity
import android.view.MotionEvent
import android.widget.LinearLayout
import android.widget.TextView

/**
 * Teclado compacto que flota encima de la vista Wayland: no la redimensiona ni la desplaza. Manda keysyms de X por
 * [enviar] (tecla, bajada). Ctrl, Alt, ❖ y ⇧ quedan pegados hasta la próxima tecla; «´» acentúa la vocal siguiente.
 * El asa ⠿ lo arrastra.
 */
@SuppressLint("ViewConstructor", "ClickableViewAccessibility")
class Teclado(ctx: Context, private val enviar: (Int, Boolean) -> Unit, private val ocultar: () -> Unit) : LinearLayout(ctx) {
    private var capa = 0 // 0 letras, 1 símbolos, 2 más símbolos
    private var acento = false
    private val pegadas = mutableSetOf<String>() // Ctrl, Alt, ❖, ⇧
    private val dp = ctx.resources.displayMetrics.density

    init {
        orientation = VERTICAL
        background = GradientDrawable().apply { setColor(0xD8202124.toInt()); cornerRadius = 14 * dp }
        val p = (4 * dp).toInt(); setPadding(p, p, p, p)
        pinta()
    }

    private fun pinta() {
        removeAllViews()
        (listOf("⠿ Esc Tab Ctrl Alt ❖ ← ↑ ↓ → ⌄") + CAPAS[capa]).forEach { fila ->
            val f = LinearLayout(context)
            fila.split(' ').forEach { f.addView(tecla(it), LayoutParams(0, (24 * dp).toInt(), PESOS[it] ?: 1f).apply { setMargins(2, 2, 2, 2) }) }
            addView(f)
        }
    }

    private fun tecla(t: String) = TextView(context).apply {
        text = when (t) { "␣" -> " "; "⇧" -> if ("⇧" in pegadas) "⬆" else "⇧"; else -> if ("⇧" in pegadas && t.length == 1) t.uppercase() else t }
        gravity = Gravity.CENTER
        setTextColor(0xFFFFFFFF.toInt()); textSize = if (t.length > 2) 10f else 13f
        val activa = t in pegadas || (t == "´" && acento)
        background = GradientDrawable().apply { setColor(if (activa) 0xFFE95420.toInt() else 0x33FFFFFF); cornerRadius = 6 * dp }
        setOnTouchListener { v, e -> toque(t, v, e); true }
    }

    private var dx = 0f; private var dy = 0f
    private var abajo: Pair<Int, List<Int>>? = null // la tecla bajada y los modificadores que se bajaron con ella
    private var repintar = false // se redibuja al soltar: quitar la tecla en pleno toque la dejaba bajada

    private fun toque(t: String, v: android.view.View, e: MotionEvent) {
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                v.alpha = 0.6f
                if (t == "⠿") { dx = translationX - e.rawX; dy = translationY - e.rawY } else baja(t)
            }
            MotionEvent.ACTION_MOVE -> if (t == "⠿") { // sin salirse de la pantalla
                val p = parent as android.view.View
                translationX = (dx + e.rawX).coerceIn(-left.toFloat(), (p.width - right).toFloat())
                translationY = (dy + e.rawY).coerceIn(-top.toFloat(), (p.height - bottom).toFloat())
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> { v.alpha = 1f; sube(); if (repintar) { repintar = false; pinta() } }
        }
    }

    private fun baja(t: String) {
        when (t) {
            "Ctrl", "Alt", "❖", "⇧" -> { if (!pegadas.remove(t)) pegadas.add(t); repintar = true; return }
            "?123" -> { capa = 1; repintar = true; return }
            "abc" -> { capa = 0; repintar = true; return }
            "=\\<" -> { capa = 2; repintar = true; return }
            "´" -> { acento = !acento; repintar = true; return }
            "⌄" -> return ocultar()
        }
        var c = t
        if (acento && c.length == 1) { c = ACENTOS[c] ?: c; acento = false }
        val sym = ESPECIALES[c] ?: CON_SHIFT[c] ?: keysym(c.single())
        val mods = (pegadas.mapNotNull { MODS[it] } + if (c in CON_SHIFT) listOf(0xffe1) else emptyList()).distinct()
        mods.forEach { enviar(it, true) } // ⇧ más la minúscula: así salen también Á, Ñ (Shift + el nivel AltGr)
        enviar(sym, true)
        abajo = sym to mods
        if (pegadas.isNotEmpty() || t == "´") { pegadas.clear(); repintar = true }
    }

    private fun sube() {
        val (sym, mods) = abajo ?: return
        enviar(sym, false)
        mods.reversed().forEach { enviar(it, false) }
        abajo = null
    }

    companion object {
        private val CAPAS = listOf(
            listOf("q w e r t y u i o p", "a s d f g h j k l ñ ´", "⇧ z x c v b n m , . ⌫", "?123 ␣ ⏎"),
            listOf("1 2 3 4 5 6 7 8 9 0", "@ # $ % & - + ( ) / '", "=\\< * \" : ; ! ? _ ⌫", "abc ␣ ⏎"),
            listOf("~ ` ^ | \\ < > [ ] { }", "€ ¿ ¡ « » ° · §", "?123 ⌫", "abc ␣ ⏎"),
        )
        private val PESOS = mapOf("␣" to 5f, "⏎" to 1.5f, "?123" to 1.5f, "abc" to 1.5f, "=\\<" to 1.5f, "⇧" to 1.5f, "⌫" to 1.5f)
        /** Nivel 4 de us+altgr-intl, que mutter no sabe pulsar: Shift + el carácter AltGr de la misma tecla. */
        private val CON_SHIFT = mapOf("¡" to 0xb9, "°" to 0xb6, "§" to 0xdf)
        private val ACENTOS = mapOf("a" to "á", "e" to "é", "i" to "í", "o" to "ó", "u" to "ú", "n" to "ñ")
        private val MODS = mapOf("Ctrl" to 0xffe3, "Alt" to 0xffe9, "❖" to 0xffeb, "⇧" to 0xffe1)
        private val ESPECIALES = mapOf("Esc" to 0xff1b, "Tab" to 0xff09, "←" to 0xff51, "↑" to 0xff52, "→" to 0xff53,
            "↓" to 0xff54, "⌫" to 0xff08, "⏎" to 0xff0d, "␣" to 0x20)

        /** Keysym de X de un carácter: Latin-1 es el mismo número; el resto, Unicode (salvo €, que tiene el suyo). */
        fun keysym(c: Char) = when { c == '€' -> 0x20ac; c.code < 0x100 -> c.code; else -> 0x01000000 or c.code }
    }
}
