#!/bin/sh
# Toolbox, pagina Services: Turbo CPU. Accende il "boost" del kernel (sulla R36S 1416 MHz); la frequenza la sceglie
# poi il governor in base al carico. Sopra HOT gradi lo mette in pausa, sotto COOL lo riaccende (senza dissipatore
# il kernel rallenta da solo a 85 C: noi ci fermiamo prima). All'avvio aspetta BOOT_WAIT secondi: se il turbo
# desse problemi, c'e' il tempo di spegnerlo.
#   turbo.sh install | remove | status | start | stop | boot | level KHZ (solo dArkOSen)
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
# dArkOSen: niente file "boost"; il turbo alza scaling_max_freq a FAST (il kernel lo tiene a 1296 MHz) e lo tiene systemd.
# Il livello si sceglie fra quelli qui sotto (turbo.sh level). Un limite gia' piu' alto non viene mai abbassato.
LEVELS="1416000 1464000 1512000"
FAST=$(cat "$D/level" 2> /dev/null)
case " $LEVELS " in *" ${FAST:-x} "*) ;; *) FAST=1416000 ;; esac
POL=$(dirname "$BOOST")/policy0
BASE=$D/base
UNIT=toolbox-turbo.service
# GPU (solo dArkOS): 520 e' il limite del sistema; 600 sta gia' nel device tree. Si alza solo col Turbo acceso.
GPU=${TB_GPU:-/sys/class/devfreq/ff400000.gpu}
GBASE=$D/gpubase
GFAST=$(cat "$D/gpu" 2> /dev/null)
[ "$GFAST" = 600000000 ] || GFAST=
# RAM (solo dArkOS): 928 esiste solo dopo l'aggiunta dalla pagina Overclock (darkos/ramoc.sh); stessa regola della GPU
RAMD=${TB_RAM:-/sys/class/devfreq/dmc}
RBASE=$D/rambase
RFAST=$(cat "$D/ram" 2> /dev/null)
[ "$RFAST" = 928000000 ] && grep -qw 928000000 "$RAMD/available_frequencies" 2> /dev/null || RFAST=
ramset() {
  g=$(cat "$RBASE" 2> /dev/null); [ -n "$g" ] && [ -w "$RAMD/max_freq" ] || return 0
  case $1 in
    1) v=$g; [ -n "$RFAST" ] && [ "$RFAST" -gt "$g" ] && v=$RFAST ;;
    0) v=$g; [ "$v" -gt 786000000 ] && v=786000000 ;;
    *) v=$g ;;
  esac
  echo "$v" > "$RAMD/max_freq"
}
gpuset() {   # 1 = turbo, 0 = pausa per il caldo, off = il limite di prima
  g=$(cat "$GBASE" 2> /dev/null); [ -n "$g" ] && [ -w "$GPU/max_freq" ] || return 0
  case $1 in
    1) v=$g; [ -n "$GFAST" ] && [ "$GFAST" -gt "$g" ] && v=$GFAST ;;
    0) v=$g; [ "$v" -gt 520000000 ] && v=520000000 ;;
    *) v=$g ;;
  esac
  echo "$v" > "$GPU/max_freq"
}
darkos() { [ "$TOOLBOX_OS" = darkos ]; }
can() {
  darkos || { [ -w "$BOOST" ]; return; }
  [ -w "$POL/scaling_max_freq" ] && grep -qw "$FAST" "$POL/scaling_available_frequencies" 2> /dev/null
}

running() { p=$(cat "$PID" 2> /dev/null); [ -n "$p" ] && kill -0 "$p" 2> /dev/null && { [ ! -r "/proc/$p/cmdline" ] || grep -q turbo "/proc/$p/cmdline"; }; }
boost() {
  if darkos; then
    can || return 0
    gpuset "$1"
    ramset "$1"
    # 1 = turbo, 0 = pausa per il caldo (mai sopra 1296), off = si rimette il limite di prima
    b=$(cat "$BASE" 2> /dev/null)
    case $1 in
      1) v=$FAST; [ "${b:-0}" -gt "$v" ] && v=$b ;;
      0) v=${b:-1296000}; [ "$v" -gt 1296000 ] && v=1296000 ;;
      *) v=$b ;;
    esac
    [ -n "$v" ] && echo "$v" > "$POL/scaling_max_freq"; return 0
  fi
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
stop() { darkos && [ -f "$UNITF" ] && systemctl stop "$UNIT" > /dev/null 2>&1; running && kill -9 "$(cat "$PID")" 2> /dev/null; rm -f "$PID"; if darkos; then boost off; else boost 0; fi; }
log() {
  echo "$(date '+%F %T') $*" >> "$LOG"
  n=$(wc -l < "$LOG" 2> /dev/null); [ "$n" -gt 200 ] && tail -n 200 "$LOG" > "$LOG.tmp" && mv "$LOG.tmp" "$LOG"
}
deg() { t=$(cat "$TEMP" 2> /dev/null); case "$t" in [0-9]*) echo $((t / 1000)) ;; *) echo 999 ;; esac; }   # senza sensore: come se fosse caldo
loop() {
  [ "$1" = boot ] && sleep "$BOOT_WAIT"
  # all'accensione il limite e' quello del sistema: e' quello da rimettere
  [ "$1" = boot ] && darkos && { c=$(cat "$POL/scaling_max_freq" 2> /dev/null); [ "${c:-0}" -gt 0 ] && echo "$c" > "$BASE"; c=$(cat "$GPU/max_freq" 2> /dev/null); [ "${c:-0}" -gt 0 ] && echo "$c" > "$GBASE"; c=$(cat "$RAMD/max_freq" 2> /dev/null); [ "${c:-0}" -gt 0 ] && echo "$c" > "$RBASE"; }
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
  can || return 1
  running && return 0
  : > "$ON"
  if darkos; then unit_start; return; fi
  if command -v setsid > /dev/null 2>&1; then setsid sh "$CTL" run "$1" > /dev/null 2>&1 < /dev/null &
  else nohup sh "$CTL" run "$1" > /dev/null 2>&1 < /dev/null & fi
  echo $! > "$PID"
}
darkos && [ -f "$APP/darkos/unit.sh" ] && . "$APP/darkos/unit.sh"
case "$1" in
  status)
    [ -f "$ON" ] && echo "installed=yes" || echo "installed=no"
    running && echo "running=yes" || echo "running=no"; echo "dir=$D"; exit 0 ;;
  run)
    echo $$ > "$PID"; b=$2
    # systemd lo lancia senza argomenti: nei primi due minuti dall'accensione vale come "boot" (si aspetta)
    darkos && [ "$(cut -d. -f1 /proc/uptime 2> /dev/null || echo 999)" -lt 120 ] 2> /dev/null && b=boot
    loop "$b" ;;
  start) start || { echo "the turbo service did not start"; exit 1; } ;;
  stop) stop ;;
  boot) [ -f "$ON" ] && start boot; exit 0 ;;
  install)
    can || { echo "this kernel has no turbo"; exit 1; }
    mkdir -p "$D"
    # il limite di adesso si legge prima di fermare, e solo se il turbo non e' gia' acceso
    c=; darkos && [ ! -f "$ON" ] && c=$(cat "$POL/scaling_max_freq" 2> /dev/null)
    [ "${c:-0}" -gt 0 ] && echo "$c" > "$BASE"
    # la GPU: anche con un turbo di prima gia' acceso, che non la toccava
    if darkos && { [ ! -f "$ON" ] || [ ! -f "$GBASE" ]; }; then c=$(cat "$GPU/max_freq" 2> /dev/null); [ "${c:-0}" -gt 0 ] && echo "$c" > "$GBASE"; fi
    if darkos && { [ ! -f "$ON" ] || [ ! -f "$RBASE" ]; }; then c=$(cat "$RAMD/max_freq" 2> /dev/null); [ "${c:-0}" -gt 0 ] && echo "$c" > "$RBASE"; fi
    stop
    cp "$APP/turbo.sh" "$CTL.new" && chmod 755 "$CTL.new" && mv "$CTL.new" "$CTL" || { rm -f "$CTL.new"; echo "could not copy the turbo files"; exit 1; }
    boot=ok
    if darkos; then
      unit_write "Toolbox CPU turbo" > /dev/null 2>&1 || boot=no
      start || { echo "the turbo service did not start"; exit 1; }
      echo "installed boot=$boot"; exit 0
    fi
    [ -f "$HOOK" ] || { mkdir -p "$USERDATA_PATH"; cp "$APP/battery/boot-hook.sh" "$HOOK.new" && chmod 755 "$HOOK.new" && mv "$HOOK.new" "$HOOK"; }
    { printf '#!/bin/sh\n# Toolbox: turbo CPU\n'; printf 'D=${USERDATA_PATH:-%s}\n' "$USERDATA_PATH"; printf '[ -f "$D/toolbox-turbo/turbo.sh" ] && sh "$D/toolbox-turbo/turbo.sh" boot\n'; } > "$D/boot-d.sh"
    sh "$HOOK" add toolbox-turbo "$D/boot-d.sh" > /dev/null 2>&1 || boot=no; rm -f "$D/boot-d.sh"
    start || { echo "the turbo service did not start"; exit 1; }
    echo "installed boot=$boot" ;;
  level)
    darkos || exit 2
    case " $LEVELS " in *" $2 "*) ;; *) echo "unknown level"; exit 1 ;; esac
    grep -qw "$2" "$POL/scaling_available_frequencies" 2> /dev/null || { echo "this kernel has no such speed"; exit 1; }
    mkdir -p "$D" && echo "$2" > "$D/level" || exit 1
    [ -f "$ON" ] && { sh "$APP/turbo.sh" install > /dev/null 2>&1 || exit 1; }
    echo "level=$2" ;;
  gpu)
    darkos || exit 2
    case "$2" in 520000000|600000000) ;; *) echo "unknown level"; exit 1 ;; esac
    grep -qw "$2" "$GPU/available_frequencies" 2> /dev/null || { echo "this kernel has no such speed"; exit 1; }
    mkdir -p "$D" && echo "$2" > "$D/gpu" || exit 1
    [ -f "$ON" ] && { sh "$APP/turbo.sh" install > /dev/null 2>&1 || exit 1; }
    echo "gpu=$2" ;;
  ram)
    darkos || exit 2
    case "$2" in 786000000|928000000) ;; *) echo "unknown level"; exit 1 ;; esac
    grep -qw "$2" "$RAMD/available_frequencies" 2> /dev/null || { echo "this kernel has no such speed"; exit 1; }
    mkdir -p "$D" && echo "$2" > "$D/ram" || exit 1
    [ -f "$ON" ] && { sh "$APP/turbo.sh" install > /dev/null 2>&1 || exit 1; }
    echo "ram=$2" ;;
  remove)
    stop
    darkos && unit_remove
    sh "$HOOK" remove toolbox-turbo > /dev/null 2>&1
    rm -f "$CTL" "$ON"
    echo "removed" ;;
  *) echo "usage: turbo.sh install | remove | status | start | stop | boot" >&2; exit 2 ;;
esac
