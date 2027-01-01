#!/bin/sh
# Toolbox, pagina Battery: solo lettura.
#   battery.sh now     -> chiave=valore: charge, status, voltage (mV), current (mA), temp (decimi di grado, solo se il sensore c'e'), chargeron, log, graphpts
#   battery.sh graph [1h|6h|12h|24h|full] -> "span=secondi,carga_completa" e poi "secondi_fa,mV,percentuale,in_carica" del CSV del registro (piu' vecchio per primo, a cubi)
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
# los puntos del grafico: ahora y cada fila se llevan a segundos "sin zona" (la hora local de las dos), asi la resta es correcta.
#   puntos 1h|6h|12h|24h|full  ->  primera linea "span=<segundos que cubre el grafico>,<1 si hay carga completa|0>", luego "segundos_antes,mV,porcentaje" (mas viejo primero),
#   promediados en ~120 cubos para que 24 h no sean 1440 puntos. "full": desde la ultima vez que estuvo llena (Full o 99%+); si no hay en 3 dias, los ultimos 3 dias.
# la escala del grafico: tension minima y maxima de TODO el registro (cache en $UD/voltaje.rango; se pone al dia con las ultimas filas)
rango() {
  c="$UD/voltaje.rango"; lo=; hi=
  [ -s "$c" ] && read lo hi < "$c" 2> /dev/null
  if [ -z "$lo" ] || [ -z "$hi" ]; then src=$(cat "$dir"/registro-*.csv 2> /dev/null); else src=$(tail -n 200 "$(ls "$dir"/registro-*.csv 2> /dev/null | tail -1)" 2> /dev/null); fi
  r=$(printf '%s\n' "$src" | awk -F, -v lo="${lo:-0}" -v hi="${hi:-0}" '$4 + 0 >= 2800 && $4 + 0 <= 4500 { v = $4 + 0; if (lo == 0 || v < lo) lo = v; if (v > hi) hi = v } END { print lo + 0, hi + 0 }')
  set -- $r; lo=$1; hi=$2
  [ "${lo:-0}" -gt 0 ] && [ "${hi:-0}" -gt 0 ] && { echo "$lo $hi" > "$c" 2> /dev/null; }
  echo "${lo:-0},${hi:-0}"
}
puntos() {
  dir=$(sed -n 's/^DIR=//p' "$UD/registro.conf" 2> /dev/null | tail -1); [ -n "$dir" ] || return 0
  vr=$(rango)
  case "$1" in 6h) rs=21600; nl=450; nf=2 ;; 12h) rs=43200; nl=800; nf=2 ;; 24h) rs=86400; nl=1500; nf=2 ;; full) rs=259200; nl=4400; nf=3 ;; *) rs=3600; nl=80; nf=2 ;; esac
  for f in $(ls "$dir"/registro-*.csv 2> /dev/null | tail -$nf); do tail -n $nl "$f" 2> /dev/null; done | tail -n $nl | awk -F, -v now="$(date '+%F %T')" -v rs=$rs -v mode="$1" -v vr="$vr" '
    function dias(y, m, d,   yy, mm) { yy = y; mm = m; if (mm <= 2) { yy--; mm += 12 } return 365 * yy + int(yy / 4) - int(yy / 100) + int(yy / 400) + int((153 * (mm - 3) + 2) / 5) + d }
    function t(s,   a) { split(s, a, /[- :]/); return dias(a[1] + 0, a[2] + 0, a[3] + 0) * 86400 + a[4] * 3600 + a[5] * 60 + a[6] }
    BEGIN { n0 = t(now); n = 0 }
    $1 ~ /^[0-9][0-9][0-9][0-9]-/ && $4 + 0 > 0 { age = n0 - t($1); if (age >= 0 && age <= (mode == "full" ? 259200 : rs) + 300) { A[n] = age; V[n] = $4; P[n] = $3; F[n] = ($2 == "Full" || $3 + 0 >= 99) ? 1 : 0; K[n] = ($6 + 0 == 1 && $5 + 0 > 0) ? 1 : 0; n++ } }
    END {
      span = rs; found = 0
      if (mode == "full") { for (i = n - 1; i >= 0; i--) if (F[i]) { span = A[i] < 600 ? 600 : A[i]; found = 1; break } }
      bs = span / 120; if (bs < 60) bs = 60
      for (i = 0; i < n; i++) if (A[i] <= span) { b = int(A[i] / bs); sa[b] += A[i]; sv[b] += V[i]; sp[b] += P[i]; sk[b] += K[i]; c[b]++ }
      print "span=" span "," found "," vr
      for (b = int(span / bs); b >= 0; b--) if (c[b]) printf "%d,%d,%d,%d\n", sa[b] / c[b], sv[b] / c[b], sp[b] / c[b], (sk[b] * 2 >= c[b]) ? 1 : 0
    }'
}
# minuti accesa a batteria dall'ultima carica piena (una riga = un minuto; spenta o in stop non scrive). Piena: attaccata,
# e Full oppure 99% con poca corriente (il misuratore dice 100% anche a meta' carica). La durata intera si stima solo
# con almeno il 20% consumato e senza ricariche in mezzo. onmin=-1: nel registro non c'e' una carica piena.
da_piena() {
  dir=$(sed -n 's/^DIR=//p' "$UD/registro.conf" 2> /dev/null | tail -1); [ -n "$dir" ] || return 0
  for f in $(ls "$dir"/registro-*.csv 2> /dev/null | tail -2); do tail -n 4400 "$f" 2> /dev/null; done | awk -F, '
    $1 ~ /^[0-9][0-9][0-9][0-9]-/ && $4 + 0 > 0 {
      if ($6 + 0 == 1 && ($2 == "Full" || ($3 + 0 >= 99 && $5 + 0 < 300))) { piena = 1; on = 0; ric = 0; pct = "" }
      else if (piena && $6 + 0 == 0) { on++; pct = $3 }
      else if (piena && $5 + 0 > 0) ric = 1 }
    END { if (!piena) { print "onmin=-1"; exit }
      print "onmin=" on + 0
      if (!ric && pct != "" && 100 - pct >= 20) print "lastsmin=" int(on * 100 / (100 - pct)) }'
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
    da_piena
    echo "graphpts=$(puntos 1h | grep -c '^[0-9]')"
    exit 0 ;;
  graph) puntos "${2:-1h}"; exit 0 ;;
  *) echo "usage: battery.sh now | graph [1h|12h|24h|full]" >&2; exit 2 ;;
esac
