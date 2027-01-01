#!/bin/sh
# Toolbox, pagina Sensors: registro delle temperature, un campione al minuto. E' un servizio a se' (non tocca quello della batteria).
#   thermals.sh install | remove | status | start | stop | boot | debug on|off
# debug: stesso servizio, lettura piu' fitta (ogni 5 s) in debug.csv con clock, turbo e carico; thermals.csv resta a un campione al minuto.
# install copia questo script in $USERDATA_PATH/toolbox-thermals e lo aggancia all'avvio con il gancho comune boot.d.
# Il CSV (epoch,cpu_mC,gpu_mC,mhz; ultimi 7 giorni) non si cancella mai. Prove: USERDATA_PATH, TOOLBOX_SYSROOT, TH_PERIOD.
APP=$(cd "$(dirname "$0")" && pwd)
if [ -z "$USERDATA_PATH" ]; then
  USERDATA_PATH=/mnt/SDCARD/.userdata/r36s
  for d in /mnt/SDCARD/.userdata/*/; do [ -f "${d}boot.env" ] && { USERDATA_PATH=${d%/}; break; }; done
fi
export USERDATA_PATH
D=$USERDATA_PATH/toolbox-thermals
CTL=$D/thermals.sh
ON=$D/on
CSV=$D/thermals.csv
DBG=$D/debug
DCSV=$D/debug.csv
DHEAD=epoch,cpu_mC,gpu_mC,cpu_mhz,max_mhz,boost,gpu_mhz,ram_mhz,load1,governor
PID=${TH_PID:-/tmp/toolbox-thermals.pid}
HOOK=$USERDATA_PATH/boot-hook.sh
S=${TOOLBOX_SYSROOT:-}
# dArkOSen (TOOLBOX_OS=darkos, da Toolbox.sh): niente boot.d, lo tiene systemd. Prove: TH_UNITDIR e un systemctl finto nel PATH.
UNIT=toolbox-thermals.service
UNITF=${TH_UNITDIR:-/etc/systemd/system}/$UNIT
darkos() { [ "$TOOLBOX_OS" = darkos ]; }
unit_write() {
  cat > "$UNITF.new" <<EOF2 && mv "$UNITF.new" "$UNITF" && systemctl daemon-reload && systemctl enable --no-reload "$UNIT"
[Unit]
Description=Toolbox temperature log
RequiresMountsFor="$D"

[Service]
Environment="USERDATA_PATH=$USERDATA_PATH" TOOLBOX_OS=darkos
ExecStart=/bin/sh "$CTL" run
Nice=10
Restart=on-failure
RestartSec=30

[Install]
WantedBy=multi-user.target
EOF2
}

running() { p=$(cat "$PID" 2> /dev/null); [ -n "$p" ] && kill -0 "$p" 2> /dev/null && { [ ! -r "/proc/$p/cmdline" ] || grep -q thermals "/proc/$p/cmdline"; }; }
# -9: avviato dal Toolbox, il servizio eredita SIGTERM bloccato e un kill normale non lo ferma
stop() { darkos && [ -f "$UNITF" ] && systemctl stop "$UNIT" > /dev/null 2>&1; running && kill -9 "$(cat "$PID")" 2> /dev/null; rm -f "$PID"; }
zone() {   # $1 = cpu | gpu: il file temp della zona che si chiama cosi' (per la cpu va bene anche soc; se manca, la prima)
  for z in "$S"/sys/class/thermal/thermal_zone*; do
    case "$(cat "$z/type" 2> /dev/null)" in
      *gpu*) [ "$1" = gpu ] && { echo "$z/temp"; return; } ;;
      *cpu* | *soc*) [ "$1" = cpu ] && { echo "$z/temp"; return; } ;;
    esac
  done
  [ "$1" = cpu ] && [ -f "$S/sys/class/thermal/thermal_zone0/temp" ] && echo "$S/sys/class/thermal/thermal_zone0/temp"
}
dev() {   # $1 = gpu | dmc: MHz dal devfreq, 0 se non c'e'
  for d in "$S"/sys/class/devfreq/*"$1"*; do v=$(cat "$d/cur_freq" 2> /dev/null); [ -n "$v" ] && { echo $((v / 1000000)); return; }; done
  echo 0
}
sample() {   # una riga di debug.csv
  p=$S/sys/devices/system/cpu/cpu0/cpufreq
  m=$(cat "$p/scaling_max_freq" 2> /dev/null); b=$(cat "$S/sys/devices/system/cpu/cpufreq/boost" 2> /dev/null)
  read -r l rest < "$S/proc/loadavg" 2> /dev/null || l=
  [ -s "$DCSV" ] || echo "$DHEAD" > "$DCSV"
  echo "$(date +%s),${ct:--1},${gt:--1},$((${k:-0} / 1000)),$((${m:-0} / 1000)),${b:--1},$(dev gpu),$(dev dmc),$l,$(cat "$p/scaling_governor" 2> /dev/null)" >> "$DCSV"
}
loop() {
  c=$(zone cpu); g=$(zone gpu); n=0; last=0; dn=0
  f=$S/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq
  while [ -f "$ON" ] && [ "$(cat "$PID" 2> /dev/null)" = "$$" ]; do   # una copia sola
    ct=$([ -n "$c" ] && cat "$c" 2> /dev/null); gt=$([ -n "$g" ] && cat "$g" 2> /dev/null); k=$(cat "$f" 2> /dev/null)
    now=$(date +%s)
    if [ ! -f "$DBG" ] || [ $((now - last)) -ge "${TH_PERIOD:-60}" ]; then
      last=$now
      echo "$now,${ct:--1},${gt:--1},$((${k:-0} / 1000))" >> "$CSV"
      n=$((n + 1))
      if [ "$n" -ge 60 ]; then   # una volta all'ora: restano le ultime 10080 righe (7 giorni)
        n=0; [ "$(wc -l < "$CSV")" -gt 10080 ] && tail -n 10080 "$CSV" > "$CSV.tmp" && mv "$CSV.tmp" "$CSV"
      fi
    fi
    if [ -f "$DBG" ]; then
      sample
      dn=$((dn + 1))
      if [ "$dn" -ge 720 ]; then   # una volta all'ora: restano le ultime 24 ore
        dn=0; [ "$(wc -l < "$DCSV")" -gt 17280 ] && { echo "$DHEAD"; tail -n 17280 "$DCSV"; } > "$DCSV.tmp" && mv "$DCSV.tmp" "$DCSV"
      fi
      sleep "${TH_DEBUG_PERIOD:-5}"
    else
      sleep "${TH_PERIOD:-60}"
    fi
  done
}
start() {
  [ -f "$CTL" ] || return 1
  running && return 0
  : > "$ON"
  if darkos; then   # il PID lo scrive 'run': si aspetta al massimo 3 s
    systemctl start "$UNIT" > /dev/null 2>&1 || return 1
    for i in 1 2 3; do running && return 0; sleep 1; done
    return 1
  fi
  if command -v setsid > /dev/null 2>&1; then setsid sh "$CTL" run > /dev/null 2>&1 < /dev/null &
  else nohup sh "$CTL" run > /dev/null 2>&1 < /dev/null & fi
  echo $! > "$PID"
}

case "$1" in
  status)
    [ -f "$CTL" ] && echo "installed=yes" || echo "installed=no"
    running && echo "running=yes" || echo "running=no"
    [ -f "$DBG" ] && echo "debug=yes" || echo "debug=no"; echo "dir=$D"; exit 0 ;;
  run) echo $$ > "$PID"; loop ;;
  debug)
    [ -f "$CTL" ] || { echo "turn on the log first"; exit 1; }
    case "$2" in on) : > "$DBG" ;; off) rm -f "$DBG" ;; *) echo "usage: thermals.sh debug on|off" >&2; exit 2 ;; esac
    # si ricopia lo script e si riavvia: vale subito, anche se sulla scheda c'era la versione di prima
    stop
    cp "$APP/thermals.sh" "$CTL.new" && chmod 755 "$CTL.new" && mv "$CTL.new" "$CTL" || { rm -f "$CTL.new"; echo "could not copy the log files"; exit 1; }
    start || { echo "the log did not start"; exit 1; }
    echo "debug=$2" ;;
  start) start || { echo "the log did not start"; exit 1; } ;;
  stop) stop ;;
  boot) [ -f "$ON" ] && start; exit 0 ;;
  install)
    mkdir -p "$D" || { echo "could not write the settings"; exit 1; }
    stop
    cp "$APP/thermals.sh" "$CTL.new" && chmod 755 "$CTL.new" && mv "$CTL.new" "$CTL" || { rm -f "$CTL.new"; echo "could not copy the log files"; exit 1; }
    boot=ok
    if darkos; then
      unit_write > /dev/null 2>&1 || boot=no
      start || { echo "the log did not start"; exit 1; }
      echo "installed boot=$boot"; exit 0
    fi
    [ -f "$HOOK" ] || { cp "$APP/battery/boot-hook.sh" "$HOOK.new" && chmod 755 "$HOOK.new" && mv "$HOOK.new" "$HOOK"; }
    { printf '#!/bin/sh\n# Toolbox: registro temperature\n'; printf 'D=${USERDATA_PATH:-%s}\n' "$USERDATA_PATH"; printf '[ -f "$D/toolbox-thermals/thermals.sh" ] && sh "$D/toolbox-thermals/thermals.sh" boot\n'; } > "$D/boot-d.sh"
    sh "$HOOK" add toolbox-thermals "$D/boot-d.sh" > /dev/null 2>&1 || boot=no; rm -f "$D/boot-d.sh"
    start || { echo "the log did not start"; exit 1; }
    echo "installed boot=$boot" ;;
  remove)
    stop
    if darkos && [ -f "$UNITF" ]; then systemctl disable "$UNIT" > /dev/null 2>&1; rm -f "$UNITF"; systemctl daemon-reload > /dev/null 2>&1; fi
    [ -f "$HOOK" ] && sh "$HOOK" remove toolbox-thermals > /dev/null 2>&1
    rm -f "$ON" "$CTL" "$DBG"
    [ -f "$CTL" ] && { echo "could not remove the log files"; exit 1; }
    echo "removed" ;;
  *) echo "usage: thermals.sh install | remove | status | start | stop | boot | debug on|off" >&2; exit 2 ;;
esac
