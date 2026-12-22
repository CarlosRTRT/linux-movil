/*
 * Protocolo entre mutter con salida directa (mutter-salida-app.patch), o puente sin ella, y libvista.so (en la app), por
 * un socket SOCK_SEQPACKET en <rootfs>/tmp/vista.sock. Mensajes de tamaño fijo, en el orden de bytes del teléfono.
 */
#pragma once
#include <stdint.h>

#define VISTA_SOCK "/tmp/vista.sock"
/* La app reserva los búferes de mutter (parche mutter-buferes-app.patch) en este otro socket. */
#define VISTA_SOCK_BUFERES "/tmp/vista-buf.sock"

/* puente -> app: hay un cuadro listo en el búfer `id`.
 *  - Sin copias: `inodo` != 0 es el inodo del dma-buf de un AHardwareBuffer que reservó la app; se muestra tal cual.
 *  - Con copia (memfd): si `con_fd`, el mensaje trae el memfd (SCM_RIGHTS) y hay que mapearlo con `tam_mapa`
 *    bytes; si no, ya se mandó antes. Los píxeles (BGRx o BGRA) empiezan en `desde`.
 * La app responde VISTA_LISTO cuando ya no usa el búfer. Puede tener tres a la vez (el de pantalla, el que
 * SurfaceFlinger ya tomó y el nuevo). */
struct vista_cuadro { uint32_t id, ancho, alto, paso, desde, tam_mapa, con_fd, formato; uint64_t inodo; };
enum { VISTA_BGRX = 0, VISTA_BGRA = 1 };

/* app <- mutter (socket de búferes): pedido de un búfer; respuesta con el paso en bytes y el dma-buf (SCM_RIGHTS). */
#define VISTA_DRM_COMPRIMIDO 0x34324241 /* DRM_FORMAT_ABGR8888: se pide comprimido (UBWC); los demás, lineales */
struct vista_pedido { uint32_t ancho, alto, formato_drm; };
struct vista_respuesta { uint32_t paso; int32_t error; };

/* app -> puente. Coordenadas en píxeles del monitor virtual. */
struct vista_evento { uint32_t tipo, a; float x, y; };
enum {
    VISTA_LISTO = 1,        /* a = id del cuadro que la app ya no usa */
    VISTA_TOQUE_BAJA = 2,   /* a = dedo, x, y */
    VISTA_TOQUE_MUEVE = 3,  /* a = dedo, x, y */
    VISTA_TOQUE_SUBE = 4,   /* a = dedo */
    VISTA_TECLA = 5,        /* a = keysym de X, x = 1 apretada / 0 soltada */
    VISTA_PUNTERO = 6,      /* x, y absolutos */
    VISTA_BOTON = 7,        /* a = botón de evdev (BTN_LEFT = 0x110), x = 1/0 */
    VISTA_RUEDA = 8,        /* a = eje (0 vertical, 1 horizontal), x = pasos */
};
