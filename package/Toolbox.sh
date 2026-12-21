#!/bin/bash
# Toolbox (R36S Store): strumenti per la console, in una finestra nello stile di ZyperOS. Per ora solo ZyperOS.
# Prove di LED, audio, schermo e tasti; cambio di schermo e board della console (r36s-boot.txt, con copia di sicurezza).
HERE="$(cd "$(dirname "$0")" && pwd)"
D="$HERE/toolbox"
if [ ! -d /mnt/SDCARD/ZyperOS ]; then
  printf "\033c\n  Toolbox needs ZyperOS.\n" > /dev/tty1; sleep 3; printf "\033c" > /dev/tty1; exit 0
fi
chmod 755 "$D/toolbox-ui" 2>/dev/null   # i file copiati via rete possono non avere il permesso di esecuzione
# tasti: li legge la finestra dal pad (SDL); la mappatura della console la da' ZyperOS (portmaster/device.txt)
L=""
[ -r /mnt/SDCARD/ZyperOS/portmaster/device.txt ] && L=$( . /mnt/SDCARD/ZyperOS/portmaster/device.txt > /dev/null 2>&1; printf '%s' "${PM_SDL_LINE:-}" )
printf '%s\n' "$L" > /tmp/gamecontrollerdb.txt
export SDL_GAMECONTROLLERCONFIG_FILE=/tmp/gamecontrollerdb.txt R36S_PAD=1 PYTHONDONTWRITEBYTECODE=1   # niente __pycache__ nella cartella dell'app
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
SDL_VIDEODRIVER=kmsdrm "$D/toolbox-ui" "$D" < /dev/null > "$D/ui.log" 2>&1
exit 0
