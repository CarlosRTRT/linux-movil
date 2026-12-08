/*
 * Protocolo entre puente (dentro de Ubuntu) y libvista.so (en la app), por un socket SOCK_SEQPACKET en
 * <rootfs>/tmp/vista.sock. Mensajes de tamaño fijo, en el orden de bytes del teléfono.
 */
#pragma once
#include <stdint.h>

#define VISTA_SOCK "/tmp/vista.sock"

/* puente -> app: hay un cuadro listo en el búfer `id`. Si `con_fd`, el mensaje trae el memfd del búfer
 * (SCM_RIGHTS) y hay que mapearlo con `tam_mapa` bytes; si no, el búfer ya se mandó antes. Los píxeles
 * (BGRx o BGRA) empiezan en `desde` dentro del mapa. La app responde con VISTA_LISTO cuando terminó de leer. */
struct vista_cuadro { uint32_t id, ancho, alto, paso, desde, tam_mapa, con_fd, formato; };
enum { VISTA_BGRX = 0, VISTA_BGRA = 1 };

/* app -> puente. Coordenadas en píxeles del monitor virtual. */
struct vista_evento { uint32_t tipo, a; float x, y; };
enum {
    VISTA_LISTO = 1,        /* a = id del cuadro ya leído */
    VISTA_TOQUE_BAJA = 2,   /* a = dedo, x, y */
    VISTA_TOQUE_MUEVE = 3,  /* a = dedo, x, y */
    VISTA_TOQUE_SUBE = 4,   /* a = dedo */
    VISTA_TECLA = 5,        /* a = keysym de X, x = 1 apretada / 0 soltada */
    VISTA_PUNTERO = 6,      /* x, y absolutos */
    VISTA_BOTON = 7,        /* a = botón de evdev (BTN_LEFT = 0x110), x = 1/0 */
    VISTA_RUEDA = 8,        /* a = eje (0 vertical, 1 horizontal), x = pasos */
};
