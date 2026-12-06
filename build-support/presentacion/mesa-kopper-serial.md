# Arreglo para Mesa: `kopperGetSyncValues` se cuelga para siempre

**Reportado a Mesa como issue: https://gitlab.freedesktop.org/mesa/mesa/-/issues/17148** (2026-12-06), sin código: las
reglas de Mesa (docs/submittingpatches.rst) no aceptan textos escritos por IA y piden declarar el código generado
(`Generated-by: LLM`). El borrador de merge request de abajo queda solo como referencia técnica: no usarlo tal cual.
El parche es `mesa-kopper-serial.patch` (contra Mesa main de 2026-11, igual en main de 2026-12).

## Título

frontends/dri/kopper: match NotifyMSC completions by serial, not sequence

## Descripción

`kopperGetSyncValues()` (used for `glXGetSyncValuesOML()` / `glXWaitForMsc()` on Zink) sends
`PresentNotifyMSC` and then waits in `xcb_wait_for_special_event()` until a `COMPLETE_NOTIFY` of kind
`NOTIFY_MSC` arrives whose `full_sequence` equals the request's cookie.

The X server stamps an event with the sequence number of the last request it has processed on that
connection, not with the sequence of the request that caused it. When the completion is delivered later
(for example at the next vblank) and another thread has sent a request on the same connection in the
meantime, the numbers differ: the matching event is discarded and the loop waits forever. With Zink the
Vulkan WSI present thread shares the Xlib connection and sends `PresentPixmap` requests constantly, so this
happens in practice.

Seen with GNOME Shell 46 (mutter's X11 compositor queries the MSC every frame through
`GLX_OML_sync_control`): under load (video playback) the compositor stops painting forever while
applications keep running. The stack of the stuck main thread:

```
poll
xcb_wait_for_special_event
kopperGetSyncValues
cogl_onscreen_swap_buffers_with_damage
...
g_main_loop_run
```

Fix: pass a unique serial in `PresentNotifyMSC` and match the completion by `serial`, the same way
`loader_dri3_wait_for_msc()` does with `send_msc_serial`. `*sbc` keeps its previous value (0: the serial was
always 0 before, and it is not a swap count).

Tested on Zink over Turnip/KGSL (Adreno 740) with GNOME Shell 46 on an Xorg-based server (termux-x11), YouTube
playback in Firefox, same session setup in both runs:

- unpatched: the compositor froze after ~6 minutes, main thread blocked in `poll()` on the X connection;
- patched: 8 minutes of playback without freezing.

The patch applies cleanly to main (checked 2026-12-05).

## Prueba (en español)

S23 Ultra, GNOME con FIFO, nuestro Turnip r2, sin el atajo de `gpu-select.so` (GNOME ve `GLX_OML_sync_control`):

| Mesa | Resultado con YouTube en Firefox |
|---|---|
| sin el arreglo (el del sistema) | se congeló a los ~6 min (hilo principal en `ppoll` con 1 descriptor) |
| con el arreglo (compilado en `/opt/mesa-zink-prueba`, `LD_LIBRARY_PATH`) | 8 min sin congelarse |

Una corrida de cada una. Para compilarlo en el teléfono hacen falta los encabezados de X11/GL
(`libxcb-glx0-dev libx11-xcb-dev libxxf86vm-dev libxext-dev libxfixes-dev libxdamage-dev libxshmfence-dev
libxrandr-dev libglvnd-dev`) y Meson con `-Dgallium-drivers=zink,freedreno -Dfreedreno-kmds=kgsl,msm -Dglx=dri
-Dglvnd=enabled`. La app sigue usando el atajo de `gpu-select.so` hasta que el arreglo llegue al Mesa que instala.
