#!/bin/sh
# Toolbox, pagina Sensors: registro delle temperature, un campione al minuto. E' un servizio a se' (non tocca quello della batteria).
#   thermals.sh install | remove | status | start | stop | boot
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
PID=${TH_PID:-/tmp/toolbox-thermals.pid}
HOOK=$USERDATA_PATH/boot-hook.sh
S=${TOOLBOX_SYSROOT:-}

running() { p=$(cat "$PID" 2> /dev/null); [ -n "$p" ] && kill -0 "$p" 2> /dev/null && { [ ! -r "/proc/$p/cmdline" ] || grep -q thermals "/proc/$p/cmdline"; }; }
stop() { running && kill "$(cat "$PID")" 2> /dev/null; rm -f "$PID"; }
zone() {   # $1 = cpu | gpu: il file temp della zona che si chiama cosi' (per la cpu va bene anche soc; se manca, la prima)
  for z in "$S"/sys/class/thermal/thermal_zone*; do
    case "$(cat "$z/type" 2> /dev/null)" in
      *gpu*) [ "$1" = gpu ] && { echo "$z/temp"; return; } ;;
      *cpu* | *soc*) [ "$1" = cpu ] && { echo "$z/temp"; return; } ;;
    esac
  done
  [ "$1" = cpu ] && [ -f "$S/sys/class/thermal/thermal_zone0/temp" ] && echo "$S/sys/class/thermal/thermal_zone0/temp"
}
loop() {
  c=$(zone cpu); g=$(zone gpu); n=0
  f=$S/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq
  while [ -f "$ON" ]; do
    ct=$([ -n "$c" ] && cat "$c" 2> /dev/null); gt=$([ -n "$g" ] && cat "$g" 2> /dev/null); k=$(cat "$f" 2> /dev/null)
    echo "$(date +%s),${ct:--1},${gt:--1},$((${k:-0} / 1000))" >> "$CSV"
    n=$((n + 1))
    if [ "$n" -ge 60 ]; then   # una volta all'ora: restano le ultime 10080 righe (7 giorni)
      n=0; [ "$(wc -l < "$CSV")" -gt 10080 ] && tail -n 10080 "$CSV" > "$CSV.tmp" && mv "$CSV.tmp" "$CSV"
    fi
    sleep "${TH_PERIOD:-60}"
  done
}
start() {
  [ -f "$CTL" ] || return 1
  running && return 0
  : > "$ON"
  if command -v setsid > /dev/null 2>&1; then setsid sh "$CTL" run > /dev/null 2>&1 < /dev/null &
  else nohup sh "$CTL" run > /dev/null 2>&1 < /dev/null & fi
  echo $! > "$PID"
}

case "$1" in
  status)
    [ -f "$CTL" ] && echo "installed=yes" || echo "installed=no"
    running && echo "running=yes" || echo "running=no"; echo "dir=$D"; exit 0 ;;
  run) loop ;;
  start) start || { echo "the log did not start"; exit 1; } ;;
  stop) stop ;;
  boot) [ -f "$ON" ] && start; exit 0 ;;
  install)
    mkdir -p "$D" || { echo "could not write the settings"; exit 1; }
    stop
    cp "$APP/thermals.sh" "$CTL.new" && chmod 755 "$CTL.new" && mv "$CTL.new" "$CTL" || { rm -f "$CTL.new"; echo "could not copy the log files"; exit 1; }
    boot=ok
    [ -f "$HOOK" ] || { cp "$APP/battery/boot-hook.sh" "$HOOK.new" && chmod 755 "$HOOK.new" && mv "$HOOK.new" "$HOOK"; }
    { printf '#!/bin/sh\n# Toolbox: registro temperature\n'; printf 'D=${USERDATA_PATH:-%s}\n' "$USERDATA_PATH"; printf '[ -f "$D/toolbox-thermals/thermals.sh" ] && sh "$D/toolbox-thermals/thermals.sh" boot\n'; } > "$D/boot-d.sh"
    sh "$HOOK" add toolbox-thermals "$D/boot-d.sh" > /dev/null 2>&1 || boot=no; rm -f "$D/boot-d.sh"
    start || { echo "the log did not start"; exit 1; }
    echo "installed boot=$boot" ;;
  remove)
    stop
    [ -f "$HOOK" ] && sh "$HOOK" remove toolbox-thermals > /dev/null 2>&1
    rm -f "$ON" "$CTL"
    [ -f "$CTL" ] && { echo "could not remove the log files"; exit 1; }
    echo "removed" ;;
  *) echo "usage: thermals.sh install | remove | status | start | stop | boot" >&2; exit 2 ;;
esac
