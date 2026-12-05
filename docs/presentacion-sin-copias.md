# Cuadros a la pantalla sin pasar por la CPU

Experimento en curso. Objetivo: que lo que dibuja la GPU desde Ubuntu llegue a la pantalla de Android sin que la CPU
copie cada cuadro.

## Cómo llega hoy un cuadro

```
App (Mesa: freedreno o Turnip/Zink) ──dma-buf lineal (DRI3)──► servidor X (termux-x11)
   ① el servidor lo copia con la CPU (pixman: EXA sin aceleración) a la pantalla raíz, un AHardwareBuffer
   ② la Activity muestrea la pantalla raíz con la GPU (EGLImage de AHardwareBuffer): sin copia
```

Con el *flip* de Present (activado desde la PR #21 con `TERMUX_X11_FORCE_FLIP=1`), un búfer a pantalla completa se
salta ①, pero al ser un fd importado la Activity lo sube con `glTexSubImage2D` (`renderer.cpp`): sigue siendo una
copia por CPU, solo que en otro sitio.

## Mediciones (S23 Ultra, glmark2 `build`, 3088×1440)

| | FPS | CPU del servidor X |
|---|---|---|
| GPU sola (`--off-screen -s 3088x1440`) | 449 | — |
| GNOME, presentando, sin flip | 212–226 | 100–128 % |
| GNOME, con flip | 268 | ~114 % |
| XFCE, sin flip / con flip | 336 / 347 | |

Presentar costaba la mitad del rendimiento y más de un núcleo de CPU. GNOME (Zink) entrega una cadena de 3 búferes de
3088×1440 con modificador 0 (lineal); se ve activando `/root/.x11-debug` (`DRI3: imported raw fd, modifier 0`).

## Lo que no se puede: importar el dma-buf en el lado de Android

Para mostrar el búfer de la app sin copias, la Activity tendría que convertirlo en textura. El driver de Android de la
Adreno 740 no lo permite:
- EGL (`dumpsys SurfaceFlinger`): no tiene `EGL_EXT_image_dma_buf_import`; solo `EGL_ANDROID_image_native_buffer`.
- Vulkan (`cmd gpu vkjson`): no tiene `VK_EXT_external_memory_dma_buf`; solo `VK_ANDROID_external_memory_android_hardware_buffer` y fd opacos.

## Lo que sí: que la memoria la reserve Android

Invertir quién reserva: un `AHardwareBuffer` (que Android muestra sin copias) y que la GPU, desde Ubuntu, dibuje en
su memoria. **Prueba de concepto superada** (`build-support/presentacion/`):

1. `ahb_srv` (NDK) reserva un `AHardwareBuffer` RGBA de 640×360 (uso GPU + CPU_READ_OFTEN) y saca su dma-buf con la
   vía pública: `AHardwareBuffer_sendHandleToUnixSocket` a un `socketpair` propio; el primer fd es el dma-buf
   (`/dmabuf:`, 921 600 bytes, stride 640 px).
2. Se lo pasa por el socket abstracto `@ahb-poc` a `vk_cliente` (Ubuntu, a través del traductor).
3. `vk_cliente` lo importa con Turnip como `VkImage` lineal (`VK_EXT_external_memory_dma_buf` +
   `VK_EXT_image_drm_format_modifier`, modificador 0, `rowPitch` = stride), lo borra a azul y copia un degradado.
4. `ahb_srv` lo lee con `AHardwareBuffer_lock`: **0 de 230 400 píxeles distintos**. Misma memoria, disposición lineal.

Cómo repetirla: compilar `ahb_srv.c` con el NDK y `vk_cliente.c` en Ubuntu (`gcc -O2 -o vk_cliente vk_cliente.c
-lvulkan`, necesita `libvulkan-dev`), y lanzar ambos con `run-as` (mismo dominio de SELinux, para el socket):
primero `ahb_srv`, luego `vk_cliente` con el traductor y `gpu`.

## Siguiente: llevarlo al servidor X y a Mesa

- **Servidor X:** crear los pixmaps de las ventanas que se presentan como `AHardwareBuffer` y entregar su dma-buf por
  DRI3 (`fds_from_pixmap`, que nuestro parche ya implementa con memoria de `dma_heap`). Al presentar, el *flip* de un
  búfer de tipo `AHardwareBuffer` ya es sin copias en termux-x11.
- **Mesa (compilación propia):** que el WSI de Vulkan para X11 cree las imágenes de la cadena pidiéndole los pixmaps
  al servidor (`CreatePixmap` + `DRI3BuffersFromPixmap`) e importando su dma-buf, en vez de reservarlas él. Cubre
  GNOME (Zink) y, más adelante, DXVK.
- **Sincronización:** el servidor no debe mostrar un búfer hasta que la GPU termine de dibujarlo (vallas de Present o
  esperar en el cliente).
