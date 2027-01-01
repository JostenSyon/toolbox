#!/bin/sh
# Toolbox: Bluetooth audio su dArkOS e derivati (bt/bt.sh passa qui quando TOOLBOX_OS=darkos: stessi comandi, stesse risposte).
# Il chip e' gia' gestito dal kernel e bluetoothd e' quello del sistema: noi aggiungiamo solo BlueALSA (il nostro, o quello del
# sistema se c'e') e mandiamo l'audio alle cuffie quando sono collegate, riscrivendo ~/.asoundrc (l'originale torna da solo).
#   bt.sh status | install | uninstall | start | stop | scan | pair MAC | forget [MAC] | connect | disconnect | pick next|prev | codec ID
#   (interni, per systemd)  bt.sh daemon | route | route-once
# Prove senza console: BT_LIB, BT_ETC, BT_HOME, BT_SYS, TH_UNITDIR, BT_SCAN e systemctl / bluetoothctl finti nel PATH.
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC=${BT_SRC:-$HERE/../bt/payload}
LIB=${BT_LIB:-/usr/local/lib/toolbox-bt}     # i file installati: sulla partizione di sistema, non si perdono aggiornando la Toolbox
ETC=${BT_ETC:-/etc}
SYS=${BT_SYS:-/sys}
UNITS=${TH_UNITDIR:-$ETC/systemd/system}
H=${BT_HOME:-$(getent passwd 1000 2> /dev/null | cut -d: -f6)}
H=${H:-/home/ark}
PROG=${BT_PROG:-/tmp/toolbox-driver.progress}
SCAN=${BT_SCAN:-/tmp/toolbox-bt.scan}
SINK=${BT_SINK:-/tmp/zyperos_btsink}          # stesso nome di ZyperOS: la Toolbox lo legge per la musica di prova
LOG=/tmp/toolbox-bt.log
DBUSF=$ETC/dbus-1/system.d/toolbox-bluealsa.conf
ALSAF=$ETC/alsa/conf.d/20-toolbox-bluealsa.conf
UA=toolbox-bluealsa.service
UR=toolbox-bt-audio.service
MARK='# toolbox-bt'
HOLD=${BT_HOLD:-/tmp/toolbox-bt.hold}     # cuffie scollegate a mano: il servizio non le richiama (si azzera al riavvio)
BUSY=${BT_BUSY:-/tmp/toolbox-bt.busy}     # cambio codec in corso: il servizio non richiama le cuffie nello stesso momento

btctl() { timeout "${BT_T:-15}" bluetoothctl "$@" 2> /dev/null | sed 's/\x1b\[[0-9;]*m//g'; }
installed() { [ -f "$LIB/installed" ]; }
complete() { [ -f "$ALSAF" ] && [ -f "$DBUSF" ] && [ -f "$UNITS/$UA" ] && [ -f "$UNITS/$UR" ] && [ -x "$(daemonbin)" ]; }
daemonbin() { if [ -x "$LIB/bluealsa" ]; then echo "$LIB/bluealsa"; else command -v bluealsa; fi; }
aplaybin() { if [ -x "$LIB/bluealsa-aplay" ]; then echo "$LIB/bluealsa-aplay"; else command -v bluealsa-aplay; fi; }
# c'e' un BlueALSA che gira su questo sistema? (il nostro chiede glibc 2.34: sugli ArkOS vecchi serve quello del sistema)
usable() { "$SRC/bin/bluealsa" --version > /dev/null 2>&1 || command -v bluealsa > /dev/null 2>&1; }
present() {
  [ -d "$SYS/class/bluetooth/hci0" ] && return 0
  for f in "$SYS"/bus/usb/devices/*/bInterfaceClass; do [ -r "$f" ] && [ "$(cat "$f")" = e0 ] && return 0; done
  return 1
}
active() { systemctl is-active --quiet "$1" 2> /dev/null; }
running() { active bluetooth && active "$UA" && [ -d "$SYS/class/bluetooth/hci0" ]; }
# gli abbinati: "devices Paired" (bluez nuovo) o "paired-devices" (vecchio)
paired() {
  l=$(btctl devices Paired | awk '$1 == "Device" { print $2 }')
  [ -n "$l" ] || l=$(btctl paired-devices | awk '$1 == "Device" { print $2 }')
  [ -n "$l" ] && echo "$l"
}
devconn() { btctl info "$1" | grep -q "Connected: yes"; }
devname() { btctl info "$1" | sed -n 's/^[[:space:]]*Alias: //p' | head -1; }
ismac() { echo "$1" | grep -qiE '^([0-9a-f]{2}:){5}[0-9a-f]{2}$'; }
# cuffie "in uso": l'ultima scelta se abbinata (e se non e' collegata ma un'altra si', quella), altrimenti la collegata, altrimenti la prima
curdev() {
  l=$(cat "$LIB/last" 2> /dev/null); all=$(paired)
  [ -n "$all" ] || return 1
  if [ -n "$l" ] && echo "$all" | grep -qx "$l"; then
    if [ -e "$LIB/picked" ] || devconn "$l"; then echo "$l"; return; fi
  fi
  for m in $all; do devconn "$m" && { echo "$m" > "$LIB/last"; echo "$m"; return; }; done
  if [ -n "$l" ] && echo "$all" | grep -qx "$l"; then echo "$l"; else echo "$all" | head -1; fi
}
a2dp_ready() { "$(aplaybin)" -l 2> /dev/null | grep -q "$1"; }
# dopo il collegamento l'audio delle cuffie arriva con un attimo di ritardo: lo si aspetta (al massimo 6 s)
wait_a2dp() { for i in 1 2 3 4 5 6; do a2dp_ready "$1" && return 0; sleep 1; done; return 0; }

# ---- l'uscita audio: ~/.asoundrc manda il "default" alle cuffie; quando non ci sono torna il file di prima
ours() { grep -q "^$MARK" "$H/.asoundrc" 2> /dev/null; }
owner() { chown "$(stat -c %u:%g "$H" 2> /dev/null || echo 1000:1000)" "$1" 2> /dev/null; return 0; }
route_to() {
  ours && grep -q "$1" "$H/.asoundrc" && return 0
  if ! ours; then
    if [ -f "$H/.asoundrc" ]; then cp -p "$H/.asoundrc" "$H/.asoundrc.toolbox-bt"; rm -f "$H/.asoundrc.toolbox-none"
    else rm -f "$H/.asoundrc.toolbox-bt"; : > "$H/.asoundrc.toolbox-none"; fi
  fi
  printf '%s: audio alle cuffie. Il file di prima torna quando si scollegano.\npcm.!default {\n  type plug\n  slave.pcm "bluealsa:DEV=%s,PROFILE=a2dp"\n}\nctl.!default { type hw card 0 }\n' "$MARK" "$1" > "$H/.asoundrc.new" &&
    mv "$H/.asoundrc.new" "$H/.asoundrc" && owner "$H/.asoundrc"
}
route_back() {
  rm -f "$SINK"
  ours || return 0
  if [ -f "$H/.asoundrc.toolbox-bt" ]; then mv "$H/.asoundrc.toolbox-bt" "$H/.asoundrc"; else rm -f "$H/.asoundrc" "$H/.asoundrc.toolbox-none"; fi
}
route_once() {
  m=$(curdev) && devconn "$m" && a2dp_ready "$m" && {
    route_to "$m"; echo "bluealsa:DEV=$m,PROFILE=a2dp" > "$SINK.new" && mv "$SINK.new" "$SINK"; return 0; }
  route_back
}
# ---- volume: i tasti della console cambiano "Playback" della scheda audio; le cuffie hanno il loro, che qui lo segue
VCONF=${BT_VCONF:-/run/toolbox-bt-ctl.conf}
btmix() { [ -f "$VCONF" ] || printf 'ctl.tbbt { type bluealsa }\n' > "$VCONF"; ALSA_CONFIG_PATH=/usr/share/alsa/alsa.conf:$VCONF amixer -D tbbt "$@" 2> /dev/null; }
sysvol() { amixer -c 0 sget Playback 2> /dev/null | sed -n 's/.*\[\([0-9]*\)%\].*/\1/p' | head -n 1; }
vol_sync() {
  [ -f "$SINK" ] || { LASTVOL=; return 0; }
  v=$(sysvol); [ -n "$v" ] && [ "$v" != "$LASTVOL" ] || return 0
  # appena collegate con la console a zero le cuffie restano come sono: non le si azzittisce da soli
  if [ -n "$LASTVOL" ] || [ "$v" -gt 0 ]; then
    c=$(btmix scontrols | sed -n "s/^Simple mixer control '\(.* - A2DP\)',.*/\1/p" | head -n 1)
    [ -n "$c" ] || return 0   # il controllo non c'e' ancora: si riprova
    btmix -q sset "$c" "$v%"
  fi
  LASTVOL=$v
}
# la scheda audio avvisa a ogni cambio: le cuffie seguono subito. Un evento vuol dire che qualcuno ha toccato il volume, anche per metterlo a zero.
vol_watch() { stdbuf -oL amixer -c 0 events 2> /dev/null | while read -r _; do [ -n "$LASTVOL" ] || LASTVOL=-; vol_sync; done; }
# ricollegamento: nessuna cuffia collegata -> si chiamano le abbinate audio, l'ultima usata per prima
isaudio() { btctl info "$1" | grep -qE "Icon: audio|Audio Sink"; }
reconnect() {
  active "$UA" || return 0
  [ -n "$(find "$BUSY" -mmin -3 2> /dev/null)" ] && return 0
  all=$(paired) || return 0
  for m in $all; do devconn "$m" && return 0; done
  l=$(cat "$LIB/last" 2> /dev/null)
  for m in $( { echo "$all" | grep -x "$l"; echo "$all" | grep -vx "$l"; } ); do
    grep -qx "$m" "$HOLD" 2> /dev/null && continue
    isaudio "$m" || continue
    BT_T=20 btctl connect "$m" > /dev/null
    devconn "$m" && return 0
  done
  return 0
}
codec_args() {
  case "$(cat "$LIB/codec" 2> /dev/null)" in
    ldac) echo "-c LDAC -c AAC" ;;
    aac) echo "-c AAC -c -LDAC" ;;
    sbcxq) echo "-c -AAC -c -LDAC --sbc-quality=xq" ;;
    sbclow) echo "-c -AAC -c -LDAC --sbc-quality=low" ;;
    *) echo "-c -AAC -c -LDAC" ;;
  esac
}

unit() {   # $1 file, $2 descrizione, $3 comando
  printf '[Unit]\nDescription=%s\nAfter=bluetooth.service\nRequires=bluetooth.service\n\n[Service]\nExecStart=/bin/sh "%s/bt.sh" %s\nEnvironment=TOOLBOX_OS=darkos\nRestart=on-failure\nRestartSec=5\n\n[Install]\nWantedBy=multi-user.target\n' "$2" "$LIB" "$3" > "$UNITS/$1.new" && mv "$UNITS/$1.new" "$UNITS/$1"
}
do_start() {
  rfkill unblock bluetooth > /dev/null 2>&1
  systemctl enable --now bluetooth > /dev/null 2>&1
  systemctl enable --now "$UA" "$UR" > /dev/null 2>&1
  btctl power on > /dev/null
  btctl pairable on > /dev/null
  for i in 1 2 3 4 5 6; do running && return 0; sleep 1; done
  return 1
}
do_stop() {
  systemctl disable --now "$UR" "$UA" > /dev/null 2>&1
  route_back
  btctl power off > /dev/null
  systemctl stop bluetooth > /dev/null 2>&1
  [ -f "$LIB/bt-was-enabled" ] || systemctl disable bluetooth > /dev/null 2>&1
  return 0
}
remove_all() {
  do_stop
  rm -f "$UNITS/$UA" "$UNITS/$UR" "$DBUSF" "$ALSAF"
  systemctl daemon-reload > /dev/null 2>&1; systemctl reload dbus > /dev/null 2>&1
  rm -rf "$LIB"
}
prog() { [ -n "$BT_QUIET" ] || { printf 'step=%s\ntotal=%s\nname=%s\nstate=%s\n' "$1" "$2" "$3" "$4" > "$PROG.tmp" && mv "$PROG.tmp" "$PROG"; }; }

case "$1" in
  status)
    if installed && [ "$HERE" != "$LIB" ] && ! cmp -s "$HERE/bt.sh" "$LIB/bt.sh"; then
      cp "$HERE/bt.sh" "$LIB/bt.sh" && active "$UR" && systemctl restart "$UR" > /dev/null 2>&1
    fi
    present && echo "module=present" || echo "module=absent"
    installed && echo "driver=installed" || echo "driver=none"
    running && echo "running=on" || echo "running=off"
    if ! installed; then echo "service=none"; elif ! complete; then echo "service=broken"; elif running; then echo "service=running"; else echo "service=stopped"; fi
    if present && [ ! -d "$SYS/class/bluetooth/hci0" ]; then echo "kernel=unsupported"; echo "kernelwhy=the system has no driver for this chip"; echo "kernelok=no"
    else echo "kernel=supported"; echo "kernelwhy="; echo "kernelok=yes"; fi
    echo "codec=$(cat "$LIB/codec" 2> /dev/null || echo sbc)"
    if installed && running; then
      m=$(curdev) && { echo "hsname=$(devname "$m")"; devconn "$m" && echo "hs=connected" || echo "hs=disconnected"; }
      echo "active=$("$(aplaybin)" -l 2> /dev/null | sed -n 's/.*A2DP (\([A-Za-z-]*\)[ )].*/\1/p' | head -1)"
    fi
    installed && running && echo "rate=$("$(aplaybin)" -l 2> /dev/null | sed -n 's/.*A2DP (.* \([0-9]*\) Hz.*/\1/p' | head -1)"
    usable && echo "payload=yes" || echo "payload=no" ;;
  install)
    N=5
    prog 1 $N "Checking the system" running
    if [ -f "$H/.bt_manager_installed_v5" ]; then echo "BT Manager is installed: remove it first" > "$LOG"; prog 1 $N "Remove BT Manager first" error; exit 3; fi
    command -v bluetoothctl > /dev/null 2>&1 && usable || { echo "no bluez or no usable bluealsa" > "$LOG"; prog 1 $N "Checking the system" error; exit 3; }
    fail() { prog "$1" $N "$2" error; BT_QUIET=1 remove_all; exit 1; }
    prog 2 $N "Copying the audio driver" running
    mkdir -p "$LIB" "${DBUSF%/*}" "${ALSAF%/*}" "$UNITS" || fail 2 "Copying the audio driver"
    cp "$HERE/bt.sh" "$LIB/bt.sh" || fail 2 "Copying the audio driver"
    if "$SRC/bin/bluealsa" --version > /dev/null 2>&1; then
      cp "$SRC/bin/bluealsa" "$SRC/bin/bluealsa-aplay" "$SRC/alsa/libasound_module_pcm_bluealsa.so" "$SRC/alsa/libasound_module_ctl_bluealsa.so" "$LIB/" &&
        chmod 755 "$LIB/bluealsa" "$LIB/bluealsa-aplay" || fail 2 "Copying the audio driver"
    fi
    prog 3 $N "Setting up the sound output" running
    cat > "$DBUSF" <<'EOF2' || fail 3 "Setting up the sound output"
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN" "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <policy user="root"><allow own_prefix="org.bluealsa"/><allow send_destination="org.bluealsa"/></policy>
  <policy group="audio"><allow send_destination="org.bluealsa"/></policy>
</busconfig>
EOF2
    L=$LIB; [ -f "$L/libasound_module_pcm_bluealsa.so" ] || L=
    {
      echo "$MARK: le cuffie per ALSA"
      [ -n "$L" ] && printf 'pcm_type.bluealsa { lib "%s/libasound_module_pcm_bluealsa.so" }\nctl_type.bluealsa { lib "%s/libasound_module_ctl_bluealsa.so" }\n' "$L" "$L"
      printf 'pcm.bluealsa {\n  @args [ DEV PROFILE ]\n  @args.DEV { type string default "00:00:00:00:00:00" }\n  @args.PROFILE { type string default "a2dp" }\n  type plug\n  slave.pcm { type bluealsa device $DEV profile $PROFILE }\n}\n'
    } > "$ALSAF" || fail 3 "Setting up the sound output"
    systemctl reload dbus > /dev/null 2>&1
    prog 4 $N "Adding the services" running
    systemctl is-enabled --quiet bluetooth 2> /dev/null && : > "$LIB/bt-was-enabled"
    unit "$UA" "Toolbox Bluetooth audio" daemon && unit "$UR" "Toolbox Bluetooth sound output" route || fail 4 "Adding the services"
    systemctl daemon-reload > /dev/null 2>&1
    : > "$LIB/installed"
    prog 5 $N "Turning Bluetooth on" running
    do_start || fail 5 "Turning Bluetooth on"
    prog 5 $N "Done" done ;;
  uninstall)
    prog 1 2 "Stopping Bluetooth" running
    remove_all
    [ -e "$LIB/installed" ] && { prog 2 2 "Removing the files" error; exit 1; }
    prog 2 2 "Done" done ;;
  start) installed || exit 3; do_start || exit 5 ;;
  stop) do_stop ;;
  repair) installed || exit 3; BT_QUIET=1 sh "$HERE/bt.sh" install ;;
  daemon) B=$(daemonbin); [ -x "$B" ] || exit 1; exec "$B" -p a2dp-source $(codec_args) ;;
  route)
    trap 'route_back; exit 0' TERM INT
    # ogni 3 s l'uscita audio; il primo tentativo di ricollegare dopo 6 s, poi ogni 20 s circa
    n=5
    vol_watch &
    while :; do route_once; n=$((n + 1)); [ "$n" -ge 7 ] && { n=0; reconnect; route_once; }; sleep 3 & wait $!; vol_sync; done ;;   # vol_sync qui: il primo allineamento dopo il collegamento
  reconnect) reconnect ;;
  route-once) route_once ;;
  scan)
    running || exit 5
    BT_T=20 btctl --timeout 12 scan on > /dev/null
    known=$(paired); : > "$SCAN.new"
    btctl devices | while read -r kind mac name; do
      [ "$kind" = Device ] && ismac "$mac" || continue
      echo "$known" | grep -qx "$mac" && continue
      echo "$name" | grep -qiE '^$|^([0-9a-f]{2}[-:]){5}[0-9a-f]{2}$' && continue   # senza nome: non si sa cos'e'
      echo "dev=$mac|$name" >> "$SCAN.new"
    done
    mv "$SCAN.new" "$SCAN"; cat "$SCAN" ;;
  pair)
    running || exit 5
    ismac "$2" || exit 2
    # senza "pairable on" l'abbinamento riesce ma la chiave non si salva: al primo riavvio dell'audio le cuffie si perdono
    btctl pairable on > /dev/null
    BT_T=30 btctl --agent NoInputNoOutput pair "$2" > /dev/null
    i=$(btctl info "$2")
    echo "$i" | grep -q "Paired: yes" || exit 6
    echo "$i" | grep -q "Bonded: no" && exit 6
    btctl trust "$2" > /dev/null
    echo "$2" > "$LIB/last"; rm -f "$LIB/picked" "$HOLD"
    for i in 1 2 3; do devconn "$2" && break; BT_T=20 btctl connect "$2" > /dev/null; sleep 2; done
    devconn "$2" || exit 7
    wait_a2dp "$2"; route_once ;;
  forget)   # senza MAC: le cuffie in uso
    m=${2:-$(curdev)}; ismac "$m" || exit 6
    btctl remove "$m" > /dev/null; paired | grep -qx "$m" && exit 7
    rm -f "$LIB/picked"; route_once ;;
  connect)
    running || exit 5
    m=$(curdev) || exit 6
    rm -f "$HOLD"
    for o in $(paired); do [ "$o" != "$m" ] && devconn "$o" && btctl disconnect "$o" > /dev/null; done
    for i in 1 2 3; do devconn "$m" && break; BT_T=20 btctl connect "$m" > /dev/null; sleep 2; done
    devconn "$m" || exit 7
    wait_a2dp "$m"; route_once ;;
  disconnect) rm -f "$LIB/picked"; m=$(curdev) && { echo "$m" >> "$HOLD"; btctl disconnect "$m" > /dev/null; }; route_back ;;
  pick)
    l=$(curdev) || exit 6; list=$(paired); n=$(echo "$list" | wc -l); i=$(echo "$list" | grep -nx "$l" | cut -d: -f1); i=${i:-1}
    if [ "$2" = prev ]; then i=$(( (i + n - 2) % n + 1 )); else i=$(( i % n + 1 )); fi
    echo "$list" | sed -n "${i}p" > "$LIB/last"; : > "$LIB/picked" ;;
  codec)
    case "$2" in sbclow|sbc|sbcxq|aac|ldac) ;; *) exit 1 ;; esac
    installed || exit 3
    echo "$2" > "$LIB/codec"
    if running; then
      : > "$BUSY"; trap 'rm -f "$BUSY"' EXIT
      systemctl restart "$UA" > /dev/null 2>&1 || exit 1
      # come su ZyperOS: si scollega, si lascia il tempo alle cuffie e si richiama piu' volte (una sola, subito, non bastava)
      m=$(curdev) && {
        btctl disconnect "$m" > /dev/null; sleep 3
        for i in 1 2 3 4; do devconn "$m" && break; BT_T=15 btctl connect "$m" > /dev/null; devconn "$m" && break; sleep 3; done
        devconn "$m" || exit 7
        wait_a2dp "$m"; route_once
      }
    fi ;;
  kernelok) exit 0 ;;
  kconfirm) exit 0 ;;
  playvol) exit 1 ;;   # il volume di sistema non arriva alle cuffie: la Toolbox abbassa da se' la musica di prova
  *) echo "usage: $0 status|install|uninstall|start|stop|scan|pair" >&2; exit 2 ;;
esac
exit 0
