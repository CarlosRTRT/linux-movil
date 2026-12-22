#!/bin/bash
# «wine» de Ubuntu Móvil: la primera vez prepara la carpeta de Windows (~/.wine) y después llama al Wine de verdad.
export WINEPREFIX="${WINEPREFIX:-$HOME/.wine}"
# Sin registros: DXVK deja un .log junto a cada juego y Wine escribe miles de líneas. Para depurar: WINEDEBUG= DXVK_LOG_LEVEL=info wine …
export WINEDEBUG="${WINEDEBUG--all}" DXVK_LOG_LEVEL="${DXVK_LOG_LEVEL-none}"
hecho="$WINEPREFIX/.ubuntu-movil-1"
if [ ! -e "$hecho" ]; then
  mkdir -p "$WINEPREFIX"
  exec 9> "$WINEPREFIX/.preparando"; flock 9
  if [ ! -e "$hecho" ]; then
    # mscoree y mshtml: sin las ventanas que ofrecen descargar Mono y Gecko
    WINEDLLOVERRIDES='mscoree,mshtml=' /usr/bin/wine wineboot -i 9>&- && /usr/bin/wineserver -w 9>&- || exit 1
    # Z: es la raíz de Ubuntu. Enlace relativo: en modo rápido, uno a «/» acaba en la raíz de Android
    ln -sfnr / "$WINEPREFIX/dosdevices/z:"
    cp /opt/dxvk/x64/*.dll "$WINEPREFIX/drive_c/windows/system32/" && cp /opt/dxvk/x32/*.dll "$WINEPREFIX/drive_c/windows/syswow64/" || exit 1
    # Direct3D por DXVK, y los compiladores de sombreadores que traiga cada juego antes que el de Wine (rechaza algunos)
    { printf 'REGEDIT4\n\n[HKEY_CURRENT_USER\\Software\\Wine\\DllOverrides]\n'
      printf '"%s"="native,builtin"\n' d3d8 d3d9 d3d10core d3d11 dxgi d3dcompiler_{33..43} d3dcompiler_46 d3dcompiler_47
    } > "$WINEPREFIX/drive_c/dxvk.reg"
    /usr/bin/wine regedit /S 'C:\dxvk.reg' 9>&- || exit 1
    rm "$WINEPREFIX/drive_c/dxvk.reg"; touch "$hecho"
  fi
  exec 9>&-
fi
exec /usr/bin/wine "$@"
