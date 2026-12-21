#!/bin/sh
# Toolbox, pagina Autostart: controlla cio' che parte all'avvio e lo ripara, senza mai toccare altro che le righe nostre.
#   startup.sh check            -> chiave=valore: cosa c'e' e in che stato (non scrive niente)
#   startup.sh plan             -> cosa cambierebbe 'restore' (non scrive niente)
#   startup.sh repair           -> rimette SOLO le righe che mancano (boot-hook.sh ensure, patch_launcher.py hook-apply)
#   startup.sh restore <copia>  -> launch.sh torna a una copia di backup-launch/ che passa sh -n e ha i segni attesi;
#                                  prima copia di sicurezza di quello che c'e' ora, dopo sh -n; mai da sola.
# Prove senza console: ZYPEROS_LAUNCH=file  USERDATA_PATH=cartella.
APP=$(cd "$(dirname "$0")" && pwd)
LAUNCH=${ZYPEROS_LAUNCH:-/mnt/SDCARD/ZyperOS/launch.sh}
if [ -z "$USERDATA_PATH" ]; then   # come boot-hook.sh: la cartella che ha boot.env
  USERDATA_PATH=/mnt/SDCARD/.userdata/r36s
  for d in /mnt/SDCARD/.userdata/*/; do [ -f "${d}boot.env" ] && { USERDATA_PATH=${d%/}; break; }; done
fi
export USERDATA_PATH
BD=$USERDATA_PATH/boot.d
BK=$USERDATA_PATH/backup-launch
# le righe esatte: devono restare uguali a boot-hook.sh (LINE) e a patch_launcher.py (HOOK, HOOK2)
HLINE='[ -d "$USERDATA_PATH/boot.d" ] && for f in "$USERDATA_PATH"/boot.d/*.sh; do [ -f "$f" ] && { timeout 10 sh "$f" > /dev/null 2>&1 & }; done || :   # zyperos boot.d'
TAB=$(printf '\t')
B1='[ -f "$USERDATA_PATH/bluetooth/boot.sh" ] && timeout 10 sh "$USERDATA_PATH/bluetooth/boot.sh" > /dev/null 2>&1   # Toolbox: Bluetooth'
B2="$TAB"'[ -f "$USERDATA_PATH/bluetooth/boot.sh" ] && timeout 10 sh "$USERDATA_PATH/bluetooth/boot.sh" remount > /dev/null 2>&1   # Toolbox: Bluetooth'
bt_installed() { [ -x "$USERDATA_PATH/bluetooth/bin/bluetoothd" ]; }
nscripts() { n=0; for f in "$BD"/*.sh; do [ -f "$f" ] && n=$((n + 1)); done; echo $n; }
sha12() { { sha256sum "$1" 2> /dev/null || shasum -a 256 "$1"; } | cut -c1-12; }

# stato (0 = non ci sono righe, 1 = come devono, 2 = ci sono ma non sono esattamente le nostre) di una riga con il suo marcatore
hook_lines() { f=$1; m=$(grep -cF -- '# zyperos boot.d' "$f"); e=$(grep -cxF -- "$HLINE" "$f"); if [ "$m" = 0 ]; then echo 0; elif [ "$m" = 1 ] && [ "$e" = 1 ]; then echo 1; else echo 2; fi; }
bt_lines() { f=$1; m=$(grep -cF -- 'bluetooth/boot.sh' "$f"); e=$(grep -cxF -e "$B1" -e "$B2" "$f"); if [ "$m" = 0 ]; then echo 0; elif [ "$m" = 2 ] && [ "$e" = 2 ] && [ "$(grep -cxF -- "$B1" "$f")" = 1 ]; then echo 1; else echo 2; fi; }

# una copia e' valida: sh -n, riconosce launch.sh (device_card), e porta le righe che oggi ci aspettiamo
valida() {
  f=$1; [ -f "$f" ] || return 1
  sh -n "$f" 2> /dev/null || return 1
  [ "$(grep -cx device_card "$f")" = 1 ] || return 1
  [ "$(hook_lines "$f")" = 2 ] && return 1
  [ "$(bt_lines "$f")" = 2 ] && return 1
  [ "$(nscripts)" = 0 ] || [ "$(hook_lines "$f")" = 1 ] || return 1
  ! bt_installed || [ "$(bt_lines "$f")" = 1 ] || return 1
  return 0
}
copie() { ls -r "$BK"/launch.sh.2* 2> /dev/null; }   # dalla piu' recente

# stessa copia di sicurezza di boot-hook.sh e patch_launcher.py (stessa cartella, stessi nomi, ultime 5)
copia() {
  mkdir -p "$BK" || return 1
  [ -e "$BK/launch.sh.orig-first" ] || cp -p "$LAUNCH" "$BK/launch.sh.orig-first" || return 1
  h=$(sha12 "$LAUNCH"); set -- "$BK"/launch.sh.*-"$h"
  [ -e "$1" ] || cp -p "$LAUNCH" "$BK/launch.sh.$(date +%Y%m%d-%H%M%S)-$h" || return 1
  n=0; for f in $(ls -r "$BK"/launch.sh.2* 2> /dev/null); do n=$((n + 1)); [ "$n" -gt 5 ] && rm -f "$f"; done
  return 0
}

case "$1" in
  check)
    if [ ! -f "$LAUNCH" ]; then echo "launch=missing"; exit 0; fi
    ns=$(nscripts); h=$(hook_lines "$LAUNCH"); b=$(bt_lines "$LAUNCH")
    if [ "$h" = 0 ]; then [ "$ns" = 0 ] && echo "hook=none" || echo "hook=missing"; elif [ "$h" = 1 ]; then echo "hook=ok"; else echo "hook=broken"; fi
    if ! bt_installed; then echo "bt=none"; elif [ "$b" = 0 ]; then echo "bt=missing"; elif [ "$b" = 1 ]; then echo "bt=ok"; else echo "bt=broken"; fi
    for f in "$BD"/*.sh; do
      [ -f "$f" ] || continue
      if [ -x "$f" ] && sh -n "$f" 2> /dev/null; then echo "script=$(basename "$f"):ok"; else echo "script=$(basename "$f"):broken"; fi
    done
    if sh -n "$LAUNCH" 2> /dev/null; then echo "syntax=ok"; else echo "syntax=broken"; fi
    echo "foreign=$([ "$h" = 2 ] || [ "$b" = 2 ] && echo 1 || echo 0)"
    echo "backups=$(copie | wc -l | tr -d ' ')"
    l=$(copie | head -1); [ -n "$l" ] && echo "latest=$(basename "$l" | cut -d. -f3 | cut -d- -f1-2)"
    for f in $(copie); do valida "$f" && { echo "restore=$f"; break; }; done
    exit 0 ;;
  plan)
    f=$2; [ -f "$LAUNCH" ] && valida "$f" || { echo "no valid copy" >&2; exit 2; }
    echo "file=$f"; echo "stamp=$(basename "$f" | cut -d. -f3 | cut -d- -f1-2)"
    echo "adds=$(grep -cvxFf "$LAUNCH" "$f")"; echo "drops=$(grep -cvxFf "$f" "$LAUNCH")"
    [ "$(hook_lines "$LAUNCH")" = 0 ] && [ "$(hook_lines "$f")" = 1 ] && echo "hook_back=1" || echo "hook_back=0"
    c=$(bt_lines "$LAUNCH"); [ "$c" = 0 ] && [ "$(bt_lines "$f")" = 1 ] && echo "bt_back=2" || echo "bt_back=0"
    exit 0 ;;
  repair)
    [ -f "$LAUNCH" ] || { echo "launch.sh not found"; exit 2; }
    if [ "$(hook_lines "$LAUNCH")" = 2 ] || [ "$(bt_lines "$LAUNCH")" = 2 ]; then echo "A line in launch.sh is not ours"; exit 2; fi
    did=0
    if [ "$(hook_lines "$LAUNCH")" = 0 ] && [ "$(nscripts)" != 0 ]; then
      [ -f "$USERDATA_PATH/boot-hook.sh" ] || { echo "boot-hook.sh is not installed"; exit 3; }
      o=$(ZYPEROS_LAUNCH="$LAUNCH" sh "$USERDATA_PATH/boot-hook.sh" ensure 2>&1) || { echo "$o" | tail -1 | cut -c1-80; exit 2; }
      [ "$(hook_lines "$LAUNCH")" = 1 ] || { echo "Autostart is still missing"; exit 2; }
      did=1
    fi
    if bt_installed && [ "$(bt_lines "$LAUNCH")" = 0 ]; then
      P=$USERDATA_PATH/bluetooth/patch_launcher.py; [ -f "$P" ] || P=$APP/bt/patch_launcher.py
      o=$(python3 "$P" hook-apply "$LAUNCH" 2>&1) || { echo "$o" | tail -1 | cut -c1-80; exit 2; }
      [ "$(bt_lines "$LAUNCH")" = 1 ] || { echo "Bluetooth start is still missing"; exit 2; }
      did=1
    fi
    sh -n "$LAUNCH" 2> /dev/null || { echo "launch.sh has an error now: use Restore"; exit 2; }
    [ "$did" = 1 ] && { copia; echo "ok"; } || echo "nothing to repair"   # la copia del file riparato: la prossima volta che un OTA lo cambia, Restore ha una copia buona
    exit 0 ;;
  restore)
    f=$2; T=$LAUNCH.rsnew
    case "$f" in "$BK"/launch.sh.2*) ;; *) echo "not a backup copy"; exit 2 ;; esac
    [ -f "$LAUNCH" ] && valida "$f" || { echo "that copy is not valid"; exit 2; }
    cp -p "$f" "$T" || { rm -f "$T"; echo "could not prepare the file"; exit 2; }   # antes de copia(): el recorte de las 5 no la puede quitar
    chmod --reference="$LAUNCH" "$T" 2> /dev/null || chmod 755 "$T"
    sh -n "$T" 2> /dev/null || { rm -f "$T"; echo "the copy does not pass sh -n"; exit 2; }
    copia || { rm -f "$T"; echo "could not save a safety copy"; exit 2; }
    S=$BK/launch.sh.before-restore; cp -p "$LAUNCH" "$S" || { rm -f "$T"; echo "could not save a safety copy"; exit 2; }
    mv "$T" "$LAUNCH" || { rm -f "$T" "$S"; echo "could not replace launch.sh"; exit 2; }
    if ! sh -n "$LAUNCH" 2> /dev/null; then cp -p "$S" "$LAUNCH"; echo "check failed, the old file is back"; exit 2; fi
    rm -f "$S"; echo "ok"; exit 0 ;;
  *) echo "usage: startup.sh check | plan <copy> | repair | restore <copy>" >&2; exit 2 ;;
esac
