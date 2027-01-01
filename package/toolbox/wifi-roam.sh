#!/bin/sh
# Toolbox, pagina Services: Wi-Fi roam. Ogni 10 s legge il segnale (wpa_cli signal_poll); sotto la soglia
# (roam.conf, THR= in dBm, di serie -78) passa al BSSID o alla rete salvata con segnale migliore.
#   wifi-roam.sh install | remove | status | start | stop | boot
# install copia questo script in $USERDATA_PATH/toolbox-wifi-roam e lo aggancia all'avvio con il gancho comune boot.d.
APP=$(cd "$(dirname "$0")" && pwd)
if [ -z "$USERDATA_PATH" ]; then
  USERDATA_PATH=/mnt/SDCARD/.userdata/r36s
  for d in /mnt/SDCARD/.userdata/*/; do [ -f "${d}boot.env" ] && { USERDATA_PATH=${d%/}; break; }; done
fi
export USERDATA_PATH
D=$USERDATA_PATH/toolbox-wifi-roam
CTL=$D/wifi-roam.sh
ON=$D/on
CONF=$D/roam.conf
LOG=$D/roam.log
PID=${WR_PID:-/tmp/toolbox-wifiroam.pid}
HOOK=$USERDATA_PATH/boot-hook.sh
UNIT=toolbox-wifi-roam.service
darkos() { [ "$TOOLBOX_OS" = darkos ]; }

running() { p=$(cat "$PID" 2> /dev/null); [ -n "$p" ] && kill -0 "$p" 2> /dev/null && { [ ! -r "/proc/$p/cmdline" ] || grep -q wifi-roam "/proc/$p/cmdline"; }; }
stop() { running && kill "$(cat "$PID")" 2> /dev/null; rm -f "$PID"; }
thr() { t=$(sed -n 's/^THR=//p' "$CONF" 2> /dev/null | tail -1); case "$t" in -[0-9]*) echo "$t" ;; *) echo -78 ;; esac; }
log() {
  echo "$(date '+%F %T') $*" >> "$LOG"
  n=$(wc -l < "$LOG" 2> /dev/null); [ "$n" -gt 500 ] && tail -n 500 "$LOG" > "$LOG.tmp" && mv "$LOG.tmp" "$LOG"
}
loop() {
  last=0
  while [ -f "$ON" ]; do
    sleep 10
    [ -f "$ON" ] || break
    st=$(wpa_cli -i wlan0 status 2> /dev/null)
    if ! echo "$st" | grep -q '^wpa_state=COMPLETED'; then
      # rete attuale assente del tutto (es. altra casa, senza la rete di sempre): alla salvata migliore che si sente
      now=$(date +%s); [ $((now - last)) -lt 60 ] && continue
      wpa_cli -i wlan0 scan > /dev/null 2>&1; sleep 3
      wpa_cli -i wlan0 scan_results > "$D/.scan.tmp" 2> /dev/null
      wpa_cli -i wlan0 list_networks > "$D/.nets.tmp" 2> /dev/null
      curid=$(echo "$st" | sed -n 's/^id=//p')
      pick=$(awk -F'\t' -v cur="$curid" 'BEGIN { bs=-999 }
        FNR==NR { if (FNR>1) idof[$2]=$1; next }
        FNR>1 { s=""; for (i=5;i<=NF;i++) s=s (i>5?" ":"") $i; if (s in idof && idof[s]!=cur && $3>bs) { bs=$3; bb=$1; bi=idof[s] } }
        END { if (bb!="") print bi, bb, bs }' "$D/.nets.tmp" "$D/.scan.tmp")
      if [ -n "$pick" ]; then
        nid=$(echo "$pick" | cut -d' ' -f1); nb=$(echo "$pick" | cut -d' ' -f2); ns=$(echo "$pick" | cut -d' ' -f3)
        wpa_cli -i wlan0 enable_network "$nid" > /dev/null 2>&1
        wpa_cli -i wlan0 select_network "$nid" > /dev/null 2>&1 && log "switch (no signal) -> net $nid ($nb, $ns dBm)"
        last=$(date +%s)
      fi
      continue
    fi
    ssid=$(echo "$st" | sed -n 's/^ssid=//p'); cur=$(echo "$st" | sed -n 's/^bssid=//p'); curid=$(echo "$st" | sed -n 's/^id=//p')
    rssi=$(wpa_cli -i wlan0 signal_poll 2> /dev/null | sed -n 's/^RSSI=//p')
    case "$rssi" in -[0-9]*) ;; *) continue ;; esac
    T=$(thr); [ "$rssi" -lt "$T" ] || continue
    now=$(date +%s); [ $((now - last)) -lt 60 ] && continue
    wpa_cli -i wlan0 scan > /dev/null 2>&1; sleep 3
    wpa_cli -i wlan0 scan_results > "$D/.scan.tmp" 2> /dev/null
    best=$(awk -v ss="$ssid" -v c="$cur" 'BEGIN { bs=-999 } FNR>1 { s=""; for (i=5;i<=NF;i++) s=s (i>5?" ":"") $i; if (s==ss && $1!=c && $3>bs) { bs=$3; bb=$1 } } END { if (bb!="") print bs, bb }' "$D/.scan.tmp")
    if [ -n "$best" ]; then
      bs=${best%% *}; bb=${best##* }
      if [ "$bs" -ge $((rssi + 8)) ]; then
        wpa_cli -i wlan0 roam "$bb" > /dev/null 2>&1 && log "roam $cur -> $bb ($rssi -> $bs dBm, thr $T)"
        last=$(date +%s); continue
      fi
    fi
    wpa_cli -i wlan0 list_networks > "$D/.nets.tmp" 2> /dev/null
    pick=$(awk -F'\t' -v cur="$curid" 'BEGIN { bs=-999 }
      FNR==NR { if (FNR>1) idof[$2]=$1; next }
      FNR>1 { s=""; for (i=5;i<=NF;i++) s=s (i>5?" ":"") $i; if (s in idof && idof[s]!=cur && $3>bs) { bs=$3; bb=$1; bi=idof[s] } }
      END { if (bb!="") print bi, bb, bs }' "$D/.nets.tmp" "$D/.scan.tmp")
    if [ -n "$pick" ]; then
      nid=$(echo "$pick" | cut -d' ' -f1); nb=$(echo "$pick" | cut -d' ' -f2); ns=$(echo "$pick" | cut -d' ' -f3)
      if [ "$ns" -ge $((rssi + 10)) ]; then
        wpa_cli -i wlan0 enable_network "$nid" > /dev/null 2>&1
        wpa_cli -i wlan0 select_network "$nid" > /dev/null 2>&1 && log "switch net $curid -> $nid ($nb, $rssi -> $ns dBm, thr $T)"
        last=$(date +%s)
      fi
    fi
  done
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
  start) start || { echo "the roam service did not start"; exit 1; } ;;
  stop) darkos && unit_stop; stop ;;
  boot) [ -f "$ON" ] && start; exit 0 ;;
  install)
    mkdir -p "$D"
    stop
    cp "$APP/wifi-roam.sh" "$CTL.new" && chmod 755 "$CTL.new" && mv "$CTL.new" "$CTL" || { rm -f "$CTL.new"; echo "could not copy the roam files"; exit 1; }
    boot=ok
    if darkos; then
      unit_write "Toolbox Wi-Fi roam" > /dev/null 2>&1 || boot=no
      start || { echo "the roam service did not start"; exit 1; }
      echo "installed boot=$boot"; exit 0
    fi
    [ -f "$HOOK" ] || { mkdir -p "$USERDATA_PATH"; cp "$APP/battery/boot-hook.sh" "$HOOK.new" && chmod 755 "$HOOK.new" && mv "$HOOK.new" "$HOOK"; }
    { printf '#!/bin/sh\n# Toolbox: Wi-Fi roam\n'; printf 'D=${USERDATA_PATH:-%s}\n' "$USERDATA_PATH"; printf '[ -f "$D/toolbox-wifi-roam/wifi-roam.sh" ] && sh "$D/toolbox-wifi-roam/wifi-roam.sh" boot\n'; } > "$D/boot-d.sh"
    sh "$HOOK" add toolbox-wifi-roam "$D/boot-d.sh" > /dev/null 2>&1 || boot=no; rm -f "$D/boot-d.sh"
    start || { echo "the roam service did not start"; exit 1; }
    echo "installed boot=$boot" ;;
  remove)
    darkos && { unit_stop; unit_remove; }
    stop
    sh "$HOOK" remove toolbox-wifi-roam > /dev/null 2>&1
    rm -f "$CTL" "$ON"
    echo "removed" ;;
  *) echo "usage: wifi-roam.sh install | remove | status | start | stop | boot" >&2; exit 2 ;;
esac
