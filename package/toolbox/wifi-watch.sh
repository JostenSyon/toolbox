#!/bin/sh
# Toolbox, pagina Wi-Fi: cane da guardia della rete. Ogni 10 s fa ping al router (gateway di default);
# se non risponde per 3 giri (~30 s), prova a recuperare: roam al nodo migliore della stessa rete,
# poi reconnect. Ogni evento finisce in watch.log con data e ora.
#   wifi-watch.sh install | remove | status | start | stop | boot
# install copia questo script in $USERDATA_PATH/toolbox-wifi-watch e lo aggancia all'avvio con il gancho comune boot.d.
APP=$(cd "$(dirname "$0")" && pwd)
if [ -z "$USERDATA_PATH" ]; then
  USERDATA_PATH=/mnt/SDCARD/.userdata/r36s
  for d in /mnt/SDCARD/.userdata/*/; do [ -f "${d}boot.env" ] && { USERDATA_PATH=${d%/}; break; }; done
fi
export USERDATA_PATH
D=$USERDATA_PATH/toolbox-wifi-watch
CTL=$D/wifi-watch.sh
ON=$D/on
LOG=$D/watch.log
PID=${WW_PID:-/tmp/toolbox-wifiwatch.pid}
HOOK=$USERDATA_PATH/boot-hook.sh
UNIT=toolbox-wifi-watch.service
darkos() { [ "$TOOLBOX_OS" = darkos ]; }

running() { p=$(cat "$PID" 2> /dev/null); [ -n "$p" ] && kill -0 "$p" 2> /dev/null && { [ ! -r "/proc/$p/cmdline" ] || grep -q wifi-watch "/proc/$p/cmdline"; }; }
stop() { running && kill "$(cat "$PID")" 2> /dev/null; rm -f "$PID"; }
log() {
  echo "$(date '+%F %T') $*" >> "$LOG"
  n=$(wc -l < "$LOG" 2> /dev/null); [ "$n" -gt 500 ] && tail -n 500 "$LOG" > "$LOG.tmp" && mv "$LOG.tmp" "$LOG"
}
thr() { t=$(sed -n 's/^THR=//p' "$USERDATA_PATH/toolbox-wifi-roam/roam.conf" 2> /dev/null | tail -1); case "$t" in -[0-9]*) echo "$t" ;; *) echo -78 ;; esac; }
gateway() {
  g=$(ip route 2> /dev/null | awk '/^default/ { print $3; exit }')
  [ -n "$g" ] && { echo "$g"; return; }
  h=$(awk '$2=="00000000" { print $3; exit }' /proc/net/route 2> /dev/null)
  [ -n "$h" ] && printf '%d.%d.%d.%d\n' "0x$(echo $h | cut -c7-8)" "0x$(echo $h | cut -c5-6)" "0x$(echo $h | cut -c3-4)" "0x$(echo $h | cut -c1-2)"
}
recover() {
  # 1) roam al nodo migliore della stessa rete (se si sente), 2) reconnect
  wpa_cli -i wlan0 scan > /dev/null 2>&1; sleep 3
  wpa_cli -i wlan0 scan_results > "$D/.scan.tmp" 2> /dev/null
  ssid=$(wpa_cli -i wlan0 status 2> /dev/null | sed -n 's/^ssid=//p'); cur=$(wpa_cli -i wlan0 status 2> /dev/null | sed -n 's/^bssid=//p')
  best=$(awk -v ss="$ssid" -v c="$cur" 'BEGIN { bs=-999 } FNR>1 { s=""; for (i=5;i<=NF;i++) s=s (i>5?" ":"") $i; if (s==ss && $1!=c && $3>bs) { bs=$3; bb=$1 } } END { if (bb!="") print bs, bb }' "$D/.scan.tmp")
  if [ -n "$best" ]; then
    bb=${best##* }
    wpa_cli -i wlan0 roam "$bb" > /dev/null 2>&1 && log "roam try -> $bb (${best%% *} dBm)" && return 0
  fi
  wpa_cli -i wlan0 reconnect > /dev/null 2>&1 && log "reconnect (no better node; ssid=$ssid)"
}
loop() {
  fails=0; last_try=0; low=0; beats=0
  log "watch started"
  while [ -f "$ON" ]; do
    sleep 10
    [ -f "$ON" ] || break
    gw=$(gateway)
    if [ -n "$gw" ] && ping -c 2 -w 3 "$gw" > /dev/null 2>&1; then
      [ "$fails" -gt 0 ] && log "router $gw reachable again"
      fails=0
      # segnale sotto soglia: lo annotiamo una volta sola per attraversamento
      rssi=$(wpa_cli -i wlan0 signal_poll 2> /dev/null | sed -n 's/^RSSI=//p')
      case "$rssi" in
        -[0-9]*)
          T=$(thr)
          if [ "$rssi" -lt "$T" ] && [ "$low" -eq 0 ]; then log "signal low: $rssi dBm (below $T)"; low=1; fi
          [ "$rssi" -ge "$T" ] && low=0 ;;
      esac
      beats=$((beats + 1))   # battito ogni 10 minuti: se il log tace, la console era in suspend
      if [ "$beats" -ge 60 ]; then beats=0; log "alive: $gw ok, ${rssi:-n/a} dBm"; fi
      continue
    fi
    fails=$((fails + 1)); low=0
    [ "$fails" -eq 1 ] && log "no ping to ${gw:-gateway} (1/3)"
    if [ "$fails" -ge 3 ]; then
      now=$(date +%s)
      if [ $((now - last_try)) -ge 60 ]; then
        log "no ping to ${gw:-gateway} for ${fails} checks: recovering"
        recover
        last_try=$(date +%s)
        sleep 5
        gw=$(gateway)
        if [ -n "$gw" ] && ping -c 2 -w 3 "$gw" > /dev/null 2>&1; then log "router $gw reachable after recovery"; fails=0
        else log "still unreachable after recovery"; fi
      fi
    fi
  done
  log "watch stopped"
}
start() {
  [ -f "$CTL" ] || return 1
  running && return 0
  : > "$ON"
  if darkos; then unit_start; return; fi
  if command -v setsid > /dev/null 2>&1; then setsid sh "$CTL" run > /dev/null 2>&1 < /dev/null &
  else nohup sh "$CTL" run > /dev/null 2>&1 < /dev/null & fi
  echo $! > "$PID"
}
darkos && [ -f "$APP/darkos/unit.sh" ] && . "$APP/darkos/unit.sh"
case "$1" in
  status)
    [ -f "$CTL" ] && echo "installed=yes" || echo "installed=no"
    running && echo "running=yes" || echo "running=no"; echo "dir=$D"; exit 0 ;;
  run) darkos && echo $$ > "$PID"; loop ;;
  start) start || { echo "the watch service did not start"; exit 1; } ;;
  stop) darkos && unit_stop; stop ;;
  boot) [ -f "$ON" ] && start; exit 0 ;;
  install)
    mkdir -p "$D"
    stop
    cp "$APP/wifi-watch.sh" "$CTL.new" && chmod 755 "$CTL.new" && mv "$CTL.new" "$CTL" || { rm -f "$CTL.new"; echo "could not copy the watch files"; exit 1; }
    boot=ok
    if darkos; then
      unit_write "Toolbox Wi-Fi watch" > /dev/null 2>&1 || boot=no
      start || { echo "the watch service did not start"; exit 1; }
      echo "installed boot=$boot"; exit 0
    fi
    [ -f "$HOOK" ] || { mkdir -p "$USERDATA_PATH"; cp "$APP/battery/boot-hook.sh" "$HOOK.new" && chmod 755 "$HOOK.new" && mv "$HOOK.new" "$HOOK"; }
    { printf '#!/bin/sh\n# Toolbox: Wi-Fi watch\n'; printf 'D=${USERDATA_PATH:-%s}\n' "$USERDATA_PATH"; printf '[ -f "$D/toolbox-wifi-watch/wifi-watch.sh" ] && sh "$D/toolbox-wifi-watch/wifi-watch.sh" boot\n'; } > "$D/boot-d.sh"
    sh "$HOOK" add toolbox-wifi-watch "$D/boot-d.sh" > /dev/null 2>&1 || boot=no; rm -f "$D/boot-d.sh"
    start || { echo "the watch service did not start"; exit 1; }
    echo "installed boot=$boot" ;;
  remove)
    darkos && { unit_stop; unit_remove; }
    stop
    sh "$HOOK" remove toolbox-wifi-watch > /dev/null 2>&1
    rm -f "$CTL" "$ON"
    echo "removed" ;;
  *) echo "usage: wifi-watch.sh install | remove | status | start | stop | boot" >&2; exit 2 ;;
esac
