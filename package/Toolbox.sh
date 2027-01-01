#!/bin/bash
# Toolbox (R36S Store): strumenti per la console, in una finestra nello stile di ZyperOS. Per ora solo ZyperOS.
# Prove di LED, audio, schermo e tasti; cambio di schermo e board della console (r36s-boot.txt, con copia di sicurezza).
HERE="$(cd "$(dirname "$0")" && pwd)"
D="$HERE/toolbox"
# dArkOSen / dArkOS (fase 1): prove di audio, schermo e tasti, Benchmark, Sensors e About; il resto dell'app resta in grigio.
# Nessun gancio all'avvio, nessuna scrittura su /mnt/SDCARD. Si rilancia con sudo, come fa ZMigrate.
if [ ! -d /mnt/SDCARD/ZyperOS ] && [ -d /roms ] && [ -r /opt/inttools/gamecontrollerdb.txt ]; then
  if [ "$(id -u)" -ne 0 ] && command -v sudo > /dev/null 2>&1; then exec sudo -- "$0" "$@"; fi
  chmod 755 "$D/toolbox-ui" 2>/dev/null
  export SDL_GAMECONTROLLERCONFIG_FILE=/opt/inttools/gamecontrollerdb.txt R36S_PAD=1 PYTHONDONTWRITEBYTECODE=1 TOOLBOX_OS=darkos USERDATA_PATH="$D/data"
  chmod 755 "$D/darkos/wpa_cli" 2>/dev/null; export PATH="$D/darkos:$PATH"   # dArkOSen non ha wpa_cli: ce n'e' uno che parla con NetworkManager
  [ -w /dev/tty1 ] && printf "\033c" > /dev/tty1
  for DRV in "${SDL_VIDEODRIVER:-kmsdrm}" "-"; do
    if [ "$DRV" = "-" ]; then unset SDL_VIDEODRIVER; else export SDL_VIDEODRIVER="$DRV"; fi
    "$D/toolbox-ui" "$D" < /dev/null > "$D/ui.log" 2>&1
    RC=$?
    [ "$RC" = 3 ] || break
  done
  [ -w /dev/tty1 ] && printf "\033c" > /dev/tty1
  exit 0
fi
if [ ! -d /mnt/SDCARD/ZyperOS ]; then
  [ -w /dev/tty1 ] && { printf "\033c\n  Toolbox needs ZyperOS.\n" > /dev/tty1; sleep 3; printf "\033c" > /dev/tty1; }   # la Brick no tiene terminal
  exit 0
fi
chmod 755 "$D/toolbox-ui" 2>/dev/null   # i file copiati via rete possono non avere il permesso di esecuzione
# tasti e dati della console: li da' ZyperOS (portmaster/device.txt): la riga dei tasti per SDL, il nome, i stick
DT=/mnt/SDCARD/ZyperOS/portmaster/device.txt
L=""; PMN=""; PMS=""
if [ -r "$DT" ]; then
  L=$( . "$DT" > /dev/null 2>&1; printf '%s' "${PM_SDL_LINE:-}" )
  PMN=$( . "$DT" > /dev/null 2>&1; printf '%s' "${PM_NAME:-}" )
  PMS=$( . "$DT" > /dev/null 2>&1; printf '%s' "${PM_ANALOG_STICKS:-0}" )
fi
printf '%s\n' "$L" > /tmp/gamecontrollerdb.txt
export SDL_GAMECONTROLLERCONFIG_FILE=/tmp/gamecontrollerdb.txt R36S_PAD=1 PYTHONDONTWRITEBYTECODE=1   # niente __pycache__ nella cartella dell'app
[ -n "$PMN" ] && export TOOLBOX_DEVICE="$PMN"
[ -n "$PMS" ] && export TOOLBOX_STICKS="$PMS"   # la schermata Tasti disegna gli stick solo se la console li ha
# aspetto: accent, chiaro/scuro, tono dello sfondo e angoli scelti in MENU > Display > Theme
eval "$(python3 "$D/zy_look.py" 2>/dev/null)"
# l'icona dello scaffale Ports segue l'accent: cartone (default), grigia o accent (icon= in toolbox/toolbox.cfg, che resta anche dopo gli aggiornamenti)
if command -v python3 > /dev/null 2>&1; then
  V=$(sed -n 's/^icon=//p' "$D/toolbox.cfg" 2>/dev/null | head -1)
  case "$V" in grey|accent|kraft) ;; *) V=kraft ;; esac
  mkdir -p "$HERE/images" && python3 "$D/make_toolbox_icon.py" "$HERE/images/Toolbox-image.png" "$V" auto > /dev/null 2>&1 || true
fi
# il hook de arranque comun (lo instala Pulso 36): si una actualizacion de ZyperOS lo quito de launch.sh, se vuelve a poner; sin Pulso no hace nada
UDX=${USERDATA_PATH:-/mnt/SDCARD/.userdata/r36s}
[ -f "$UDX/boot-hook.sh" ] && USERDATA_PATH="$UDX" sh "$UDX/boot-hook.sh" ensure > /dev/null 2>&1
# video: il driver lo sceglie ZyperOS per ogni console (device.sh: pvrfb sulla Brick, kmsdrm sull'R36S); kmsdrm solo se nessuno
# l'ha impostato. Se SDL non parte (uscita 3) si prova con gli altri, poi con quello di default di SDL.
ZY_DRV="${SDL_VIDEODRIVER:-}"
CRASH="$D/crash.log"
TRIED=""
for DRV in "${SDL_VIDEODRIVER:-kmsdrm}" kmsdrm "-"; do
  case " $TRIED " in *" $DRV "*) continue ;; esac
  TRIED="$TRIED $DRV"
  if [ "$DRV" = "-" ]; then unset SDL_VIDEODRIVER; else export SDL_VIDEODRIVER="$DRV"; fi
  "$D/toolbox-ui" "$D" < /dev/null > "$D/ui.log" 2>&1
  RC=$?
  [ "$RC" = 3 ] || break
done
# si es una caida (o SDL no arranco con ningun driver) se escribe crash.log: se puede mandar tal cual, sin datos personales
if [ "$RC" != 0 ]; then
  [ -f "$CRASH" ] && mv -f "$CRASH" "$CRASH.1"
  {
    echo "Toolbox crash report"
    echo "date: $(date '+%F %T')"
    echo "version: $(head -1 "$D/version.txt" 2>/dev/null)"
    echo "exit code: $RC$( [ "$RC" -gt 128 ] 2>/dev/null && echo " (signal $((RC - 128)): $(kill -l $((RC - 128)) 2>/dev/null))" )"
    echo "device: ${PMN:-unknown} ($(uname -m), kernel $(uname -r))"
    echo "video drivers tried:$TRIED (system said: '${ZY_DRV:-}')"
    echo "SDL_RENDER_DRIVER: ${SDL_RENDER_DRIVER:-}"
    echo "gamecontroller line: $( [ -s /tmp/gamecontrollerdb.txt ] && echo present || echo missing )"
    echo "--- missing libraries"
    if command -v ldd > /dev/null 2>&1; then ldd "$D/toolbox-ui" 2>&1 | grep -i "not found" || echo none; else echo "(no ldd)"; fi
    echo "--- ui.log (last 40 lines)"
    tail -n 40 "$D/ui.log" 2>/dev/null
    echo "--- kernel (last relevant lines)"
    dmesg 2> /dev/null | grep -iE 'segfault|toolbox|killed process|out of memory|drm|pvr|mali|fb[0-9]|sdl' | tail -n 15
  } > "$CRASH" 2>&1
fi
exit 0
