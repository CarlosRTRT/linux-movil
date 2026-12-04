package com.coddily.ubuntu

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import java.io.File
import java.io.FileInputStream
import kotlin.concurrent.thread

/**
 * Sonido del escritorio: PulseAudio (dentro de Ubuntu o Kali) escribe PCM de 16 bits, 48 kHz y estéreo en la
 * tubería <rootfs>/tmp/.audio-pipe (module-pipe-sink, ver start.sh) y aquí se reproduce con AudioTrack.
 * PulseAudio escribe también el silencio: tras 1 s seguido, la pista se pausa para no gastar batería.
 */
object Audio {
    private const val TASA = 48000
    private const val BLOQUE = TASA * 4 / 50 // 20 ms
    @Volatile private var hilo: Thread? = null

    fun iniciar(root: File) {
        detener()
        val fifo = File(root, "tmp/.audio-pipe")
        hilo = thread(name = "audio", isDaemon = true) {
            while (!Thread.currentThread().isInterrupted) {
                if (fifo.exists()) runCatching { reproducir(fifo) }.onFailure { AppLog.add("Sonido: $it") }
                try { Thread.sleep(500) } catch (_: InterruptedException) { return@thread }
            }
        }
    }

    /** La lectura de la tubería acaba sola cuando PulseAudio muere (al detener el escritorio). */
    fun detener() { hilo?.interrupt(); hilo = null }

    private fun reproducir(fifo: File) {
        val min = AudioTrack.getMinBufferSize(TASA, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT)
        val pista = AudioTrack.Builder()
            .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setAudioFormat(AudioFormat.Builder().setSampleRate(TASA).setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build())
            .setBufferSizeInBytes(maxOf(min, TASA * 4 / 10)) // ~100 ms
            .setTransferMode(AudioTrack.MODE_STREAM)
            .build()
        try {
            FileInputStream(fifo).use { entrada ->
                val buf = ByteArray(BLOQUE)
                var silencio = 0
                while (!Thread.currentThread().isInterrupted) {
                    val n = entrada.read(buf)
                    if (n <= 0) break
                    var cero = true
                    for (i in 0 until n) if (buf[i].toInt() != 0) { cero = false; break }
                    if (cero) {
                        silencio += n
                        if (silencio > TASA * 4) { // 1 s de silencio: pausar
                            if (pista.playState == AudioTrack.PLAYSTATE_PLAYING) { pista.pause(); pista.flush() }
                            continue
                        }
                    } else silencio = 0
                    if (pista.playState != AudioTrack.PLAYSTATE_PLAYING) pista.play()
                    pista.write(buf, 0, n)
                }
            }
        } finally {
            pista.release()
        }
    }
}
