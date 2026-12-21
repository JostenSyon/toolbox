#!/bin/sh
# Toolbox, pagina Battery: solo lettura.
#   battery.sh now     -> chiave=valore: charge, status, voltage (mV), current (mA), temp (decimi di grado, solo se il sensore c'e'), chargeron, log, graphpts
#   battery.sh graph   -> gli ultimi ~60 minuti del CSV del registro: "secondi_fa,mV,percentuale" (piu' vecchio per primo)
# Come il registro di Pulso 36: ZyperOS ha voltage_avg e current_avg (non _now); il kernel dice "Not charging" anche se carica.
# Prove senza console: SYS=cartella finta (al posto di /sys), USERDATA_PATH=cartella, PULSO_UD=cartella.
SYS=${SYS:-/sys}
if [ -z "$USERDATA_PATH" ]; then
  USERDATA_PATH=/mnt/SDCARD/.userdata/r36s
  for d in /mnt/SDCARD/.userdata/*/; do [ -f "${d}boot.env" ] && { USERDATA_PATH=${d%/}; break; }; done
fi
UD=${PULSO_UD:-$USERDATA_PATH/pulso36}
leer() { cat "$1" 2> /dev/null; }
leer_uno() { for f in "$@"; do [ -r "$f" ] && { cat "$f" 2> /dev/null; return; }; done; echo 0; }
bateria() { for p in "$SYS"/class/power_supply/*; do [ "$(leer "$p/type")" = Battery ] && { echo "$p"; return; }; done; }
cargador() { for p in "$SYS"/class/power_supply/*; do [ "$(leer "$p/type")" != Battery ] && [ "$(leer "$p/online")" = 1 ] && { echo 1; return; }; done; echo 0; }
# los puntos de la ultima hora: ahora y cada fila se llevan a segundos "sin zona" (la hora local de las dos), asi la resta es correcta
puntos() {
  dir=$(sed -n 's/^DIR=//p' "$UD/registro.conf" 2> /dev/null | tail -1); [ -n "$dir" ] || return 0
  for f in $(ls "$dir"/registro-*.csv 2> /dev/null | tail -2); do tail -n 80 "$f" 2> /dev/null; done | tail -n 80 | awk -F, -v now="$(date '+%F %T')" '
    function sec(s,   a, b) { split(s, a, /[- :]/); return ((a[1] * 372 + a[2] * 31 + a[3]) * 24 + a[4]) * 3600 + a[5] * 60 + a[6] }
    function dias(y, m, d,   yy, mm) { yy = y; mm = m; if (mm <= 2) { yy--; mm += 12 } return 365 * yy + int(yy / 4) - int(yy / 100) + int(yy / 400) + int((153 * (mm - 3) + 2) / 5) + d }
    function t(s,   a) { split(s, a, /[- :]/); return dias(a[1] + 0, a[2] + 0, a[3] + 0) * 86400 + a[4] * 3600 + a[5] * 60 + a[6] }
    BEGIN { n0 = t(now) }
    $1 ~ /^[0-9][0-9][0-9][0-9]-/ && $4 + 0 > 0 { age = n0 - t($1); if (age >= 0 && age <= 3900) print age "," $4 "," $3 }'
}
case "$1" in
  now)
    B=$(bateria)
    if [ -z "$B" ]; then echo "battery=none"; exit 0; fi
    c=$(sed -n 's/^POWER_SUPPLY_CAPACITY=//p' "$B/uevent" 2> /dev/null); echo "charge=${c:-$(leer "$B/capacity")}"
    v=$(( $(leer_uno "$B/voltage_now" "$B/voltage_avg") / 1000 )); a=$(( $(leer_uno "$B/current_now" "$B/current_avg") / 1000 ))
    car=$(cargador); est=$(leer "$B/status")
    [ "$est" = "Not charging" ] && [ "$car" = 1 ] && [ "$a" -gt 100 ] && est=Charging
    echo "status=$est"; echo "voltage=$v"; echo "current=$a"; echo "chargeron=$car"
    [ -r "$B/temp" ] && echo "temp=$(leer "$B/temp")"
    if [ ! -f "$UD/pulso36-registro-sd" ] || [ ! -f "$UD/registro.conf" ]; then echo "log=none"
    elif sh "$UD/pulso36-registro-sd" status > /dev/null 2>&1; then echo "log=running"; else echo "log=off"; fi
    echo "graphpts=$(puntos | wc -l | tr -d ' ')"
    exit 0 ;;
  graph) puntos; exit 0 ;;
  *) echo "usage: battery.sh now | graph" >&2; exit 2 ;;
esac
