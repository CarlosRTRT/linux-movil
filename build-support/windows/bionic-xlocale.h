/*
 * Solo para compilar termux-x11 en Windows. NTFS no distingue mayúsculas: el <xlocale.h> que pide
 * <time.h> de bionic (Android) resuelve a X11/Xlocale.h de libX11, y locale_t queda sin definir.
 * Se incluye antes que nada (-include) y define lo mismo que el xlocale.h de bionic.
 */
#ifndef _XLOCALE_H_
#define _XLOCALE_H_
struct __locale_t;
typedef struct __locale_t* locale_t;
#endif
