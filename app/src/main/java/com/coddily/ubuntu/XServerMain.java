package com.coddily.ubuntu;

import androidx.annotation.Keep;

/**
 * Punto de entrada del servidor X (termux-x11) cuando se lanza con app_process.
 *
 * Nuestro APK guarda las .so comprimidas (proot necesita que Android las extraiga para poder
 * ejecutarlo), pero CmdEntryPoint intenta cargar libXlorie.so directamente desde el APK. Por eso
 * se lanza con un classpath que solo tiene los .dex: CmdEntryPoint no encuentra la librería ahí y
 * se salta su carga, y nosotros la cargamos antes desde las librerías ya extraídas.
 */
@Keep
public final class XServerMain {
    public static void main(String[] args) throws Throwable {
        System.load(System.getenv("XLORIE_LIB"));
        com.termux.x11.CmdEntryPoint.main(args);
    }
}
