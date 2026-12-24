#!/bin/sh
# Toolbox, pagina Services: cosa gira ORA. Solo lettura (check); restart riavvia un servizio NOSTRO con gli script che ci sono gia'.
#   services.sh check            -> chiave=valore
#   services.sh restart bt|reg   -> bt.sh stop + start  /  pulso36-registro-sd stop + start
# Prove senza console: USERDATA_PATH=cartella, SV_SWAPS=file al posto di /proc/swaps, un pidof finto nel PATH.
APP=$(cd "$(dirname "$0")" && pwd)
if [ -z "$USERDATA_PATH" ]; then
  USERDATA_PATH=/mnt/SDCARD/.userdata/r36s
  for d in /mnt/SDCARD/.userdata/*/; do [ -f "${d}boot.env" ] && { USERDATA_PATH=${d%/}; break; }; done
fi
export USERDATA_PATH
UD=${PULSO_UD:-$USERDATA_PATH/pulso36}
BTD=$USERDATA_PATH/bluetooth
up() { [ -n "$(pidof "$1" 2> /dev/null)" ]; }
now() { date +%s; }
mtime() { stat -c %Y "$1" 2> /dev/null || stat -f %m "$1" 2> /dev/null || date -r "$1" +%s 2> /dev/null; }   # la consola (busybox) no tiene stat: date -r

case "$1" in
  check)
    # Bluetooth: bluetoothd + bluealsa + el chip (hci0); "want" = ZyperOS lo tiene encendido (BLUETOOTH=1 en boot.env)
    if [ ! -x "$BTD/bin/bluetoothd" ]; then echo "bt=none"
    elif up bluetoothd && up bluealsa && [ -d /sys/class/bluetooth/hci0 -o -n "$SV_FAKE_HCI" ]; then echo "bt=running"
    elif up bluetoothd || up bluealsa; then echo "bt=partial"
    else echo "bt=stopped"; fi
    grep -qE "^BLUETOOTH=('1'|1)$" "$USERDATA_PATH/boot.env" 2> /dev/null && echo "btwant=1" || echo "btwant=0"
    # registro de bateria: el proceso (pulso36-registro-sd status) y la ultima linea del CSV (el archivo se toca cada minuto)
    if [ ! -f "$UD/pulso36-registro-sd" ] || [ ! -f "$UD/registro.conf" ]; then echo "reg=none"
    else
      want=0; [ -e "$UD/registro.on" ] && want=1
      if sh "$UD/pulso36-registro-sd" status > /dev/null 2>&1; then
        dir=$(sed -n 's/^DIR=//p' "$UD/registro.conf" | tail -1); f=$(ls -t "$dir"/registro-*.csv 2> /dev/null | head -1)
        if [ -n "$f" ]; then m=$(mtime "$f"); if [ -n "$m" ]; then age=$(( $(now) - m )); [ "$age" -lt 0 ] && age=0; else age=99999; fi; else age=99999; fi
        # primer minuto: el registro escribe su primera linea a los 60 s; sesion.txt (la escribe al arrancar) dice cuando empezo
        boot=0; ses=$(mtime "$dir/sesion.txt"); [ -n "$ses" ] && [ "$(( $(now) - ses ))" -ge 0 ] && [ "$(( $(now) - ses ))" -lt 150 ] && boot=1
        echo "regage=$age"; if [ "$age" -le 90 ]; then echo "reg=running"; elif [ "$boot" = 1 ] && [ "$(sed -n 1p "$dir/sesion.txt" 2> /dev/null)" = encendida ]; then echo "reg=booting"; else echo "reg=stuck"; fi
      elif [ "$want" = 1 ]; then echo "reg=dead"; else echo "reg=off"; fi
    fi
    # servicios nativos de ZyperOS (los comprobo la sesion principal en la consola)
    for p in wpa_supplicant hwdog jackswitch dropbear; do up $p && echo "sys_$p=1" || echo "sys_$p=0"; done
    grep -q '^/dev/zram0 ' "${SV_SWAPS:-/proc/swaps}" 2> /dev/null && echo "sys_zram=1" || echo "sys_zram=0"
    exit 0 ;;
  restart)
    case "$2" in
      bt) [ -f "$APP/bt/bt.sh" ] || exit 3; sh "$APP/bt/bt.sh" stop > /dev/null 2>&1; sh "$APP/bt/bt.sh" start > /dev/null 2>&1; exit $? ;;
      reg) [ -f "$UD/pulso36-registro-sd" ] || exit 3; sh "$UD/pulso36-registro-sd" stop > /dev/null 2>&1; sh "$UD/pulso36-registro-sd" start > /dev/null 2>&1; exit $? ;;
      *) exit 2 ;;
    esac ;;
  *) echo "usage: services.sh check | restart bt|reg" >&2; exit 2 ;;
esac
