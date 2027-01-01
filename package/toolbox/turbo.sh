#!/bin/sh
# Toolbox, pagina Services: Turbo CPU. Accende il "boost" del kernel (sulla R36S 1416 MHz); la frequenza la sceglie
# poi il governor in base al carico. Sopra HOT gradi lo mette in pausa, sotto COOL lo riaccende (senza dissipatore
# il kernel rallenta da solo a 85 C: noi ci fermiamo prima). All'avvio aspetta BOOT_WAIT secondi: se il turbo
# desse problemi, c'e' il tempo di spegnerlo.
#   turbo.sh install | remove | status | start | stop | boot
# install copia questo script in $USERDATA_PATH/toolbox-turbo e lo aggancia all'avvio con il gancho comune boot.d.
APP=$(cd "$(dirname "$0")" && pwd)
if [ -z "$USERDATA_PATH" ]; then
  USERDATA_PATH=/mnt/SDCARD/.userdata/r36s
  for d in /mnt/SDCARD/.userdata/*/; do [ -f "${d}boot.env" ] && { USERDATA_PATH=${d%/}; break; }; done
fi
export USERDATA_PATH
D=$USERDATA_PATH/toolbox-turbo
CTL=$D/turbo.sh
ON=$D/on
LOG=$D/turbo.log
PID=${TB_PID:-/tmp/toolbox-turbo.pid}
HOOK=$USERDATA_PATH/boot-hook.sh
BOOST=${TB_BOOST:-/sys/devices/system/cpu/cpufreq/boost}
TEMP=${TB_TEMP:-/sys/class/thermal/thermal_zone0/temp}
HOT=84
COOL=78
BOOT_WAIT=${TB_BOOT_WAIT:-30}
STEP=${TB_STEP:-5}

running() { p=$(cat "$PID" 2> /dev/null); [ -n "$p" ] && kill -0 "$p" 2> /dev/null && { [ ! -r "/proc/$p/cmdline" ] || grep -q turbo "/proc/$p/cmdline"; }; }
boost() {
  [ -w "$BOOST" ] || return 0
  echo "$1" > "$BOOST"
  # spegnere il boost non basta: il limite puo' restare a quello del turbo, quindi si scrive anche scaling_max_freq
  P=$(dirname "$BOOST")/policy0
  [ -w "$P/scaling_max_freq" ] || return 0
  if [ "$1" = 1 ]; then l=$(cat "$P/scaling_available_frequencies" "$P/scaling_boost_frequencies" 2> /dev/null)
  else l=$(cat "$P/scaling_available_frequencies" 2> /dev/null); fi
  m=$(echo $l | tr ' ' '\n' | sort -n | tail -n 1)
  [ -n "$m" ] && echo "$m" > "$P/scaling_max_freq"
  return 0
}
# -9: avviato dal Toolbox, il servizio eredita SIGTERM bloccato e un kill normale non lo ferma
stop() { running && kill -9 "$(cat "$PID")" 2> /dev/null; rm -f "$PID"; boost 0; }
log() {
  echo "$(date '+%F %T') $*" >> "$LOG"
  n=$(wc -l < "$LOG" 2> /dev/null); [ "$n" -gt 200 ] && tail -n 200 "$LOG" > "$LOG.tmp" && mv "$LOG.tmp" "$LOG"
}
deg() { t=$(cat "$TEMP" 2> /dev/null); case "$t" in [0-9]*) echo $((t / 1000)) ;; *) echo 999 ;; esac; }   # senza sensore: come se fosse caldo
loop() {
  [ "$1" = boot ] && sleep "$BOOT_WAIT"
  state=new
  while [ -f "$ON" ] && [ "$(cat "$PID" 2> /dev/null)" = "$$" ]; do   # una copia sola: se il file del PID e' di un'altra, esce
    t=$(deg)
    case $state in
      new) if [ "$t" -ge "$HOT" ]; then boost 0; state=hot; else boost 1; state=on; fi; log "turbo $state at $t C" ;;
      on) [ "$t" -ge "$HOT" ] && { boost 0; state=hot; log "paused at $t C"; } ;;
      hot) [ "$t" -le "$COOL" ] && { boost 1; state=on; log "back on at $t C"; } ;;
    esac
    sleep "$STEP"
  done
}
start() {
  [ -f "$CTL" ] || return 1
  [ -w "$BOOST" ] || return 1
  running && return 0
  : > "$ON"
  if command -v setsid > /dev/null 2>&1; then setsid sh "$CTL" run "$1" > /dev/null 2>&1 < /dev/null &
  else nohup sh "$CTL" run "$1" > /dev/null 2>&1 < /dev/null & fi
  echo $! > "$PID"
}
case "$1" in
  status)
    [ -f "$ON" ] && echo "installed=yes" || echo "installed=no"
    running && echo "running=yes" || echo "running=no"; echo "dir=$D"; exit 0 ;;
  run) echo $$ > "$PID"; loop "$2" ;;
  start) start || { echo "the turbo service did not start"; exit 1; } ;;
  stop) stop ;;
  boot) [ -f "$ON" ] && start boot; exit 0 ;;
  install)
    [ -w "$BOOST" ] || { echo "this kernel has no turbo"; exit 1; }
    mkdir -p "$D"
    stop
    cp "$APP/turbo.sh" "$CTL.new" && chmod 755 "$CTL.new" && mv "$CTL.new" "$CTL" || { rm -f "$CTL.new"; echo "could not copy the turbo files"; exit 1; }
    boot=ok
    [ -f "$HOOK" ] || { mkdir -p "$USERDATA_PATH"; cp "$APP/battery/boot-hook.sh" "$HOOK.new" && chmod 755 "$HOOK.new" && mv "$HOOK.new" "$HOOK"; }
    { printf '#!/bin/sh\n# Toolbox: turbo CPU\n'; printf 'D=${USERDATA_PATH:-%s}\n' "$USERDATA_PATH"; printf '[ -f "$D/toolbox-turbo/turbo.sh" ] && sh "$D/toolbox-turbo/turbo.sh" boot\n'; } > "$D/boot-d.sh"
    sh "$HOOK" add toolbox-turbo "$D/boot-d.sh" > /dev/null 2>&1 || boot=no; rm -f "$D/boot-d.sh"
    start || { echo "the turbo service did not start"; exit 1; }
    echo "installed boot=$boot" ;;
  remove)
    stop
    sh "$HOOK" remove toolbox-turbo > /dev/null 2>&1
    rm -f "$CTL" "$ON"
    echo "removed" ;;
  *) echo "usage: turbo.sh install | remove | status | start | stop | boot" >&2; exit 2 ;;
esac
