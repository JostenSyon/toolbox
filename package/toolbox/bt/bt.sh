#!/bin/sh
# Toolbox: Bluetooth per le R36S con un chip Bluetooth USB (es. RTL8723BU saldato).
# Uso: bt.sh status | install | uninstall | start | stop
# Tutto sta sulla SD (nessun file di sistema viene toccato, la root e' in sola lettura): si toglie con "uninstall".
HERE="$(cd "$(dirname "$0")" && pwd)"
# dArkOS e derivati: il chip e bluetoothd sono del sistema, lo script e' un altro (stessi comandi, stesse risposte)
[ "$TOOLBOX_OS" = darkos ] && exec sh "$HERE/../darkos/bt.sh" "$@"
SRC="$HERE/payload"                                   # i file da installare (viaggiano con l'app)
KEEP=${BT_KEEP:-/mnt/SDCARD/.userdata/r36s/bluetooth-pairings.img}   # copia degli abbinamenti, fuori dalla cartella del driver
DEST=${BT_DEST:-/mnt/SDCARD/.userdata/r36s/bluetooth}             # dove vive il driver installato
LOG=/tmp/toolbox-bt.log
PROG=${BT_PROG:-/tmp/toolbox-driver.progress}   # il progresso di install/uninstall, per la Toolbox
MODS="ecc ecdh_generic rfkill bluetooth btintel btbcm btmtk btrtl btusb"   # l'ordine conta

# portkeys: i tasti del volume dentro una porta. Quello di ZyperOS non manda il volume alle cuffie; quello nel payload si': lo segue (/tmp/zyperos_btsink -> mixer bluealsa).
# Si sostituisce solo il portkeys di ZyperOS 1.1.2 (PK_STOCK): con un altro (aggiornamento) si lascia stare. L'originale resta in portkeys.btorig e torna con la disinstallazione.
PK=${BT_PK:-/mnt/SDCARD/ZyperOS/portkeys}
PK_STOCK=1e37ebdf1376eb741b84458842baefb6
sum_of() { md5sum "$1" 2>/dev/null | cut -d' ' -f1; }
pk_apply() {
  [ -f "$DEST/portkeys" ] && [ -f "$PK" ] || return 0
  cur=$(sum_of "$PK"); [ "$cur" = "$(sum_of "$DEST/portkeys")" ] && return 0   # gia' il nostro
  [ "$cur" = "$PK_STOCK" ] || return 0
  [ -f "$PK.btorig" ] || cp -p "$PK" "$PK.btorig" || return 1
  cp "$DEST/portkeys" "$PK.new" && chmod 755 "$PK.new" && mv "$PK.new" "$PK"   # rename: un portkeys in uso non si tocca
}
pk_revert() {
  [ -f "$PK.btorig" ] || return 0
  if [ -f "$DEST/portkeys" ] && [ "$(sum_of "$PK")" = "$(sum_of "$DEST/portkeys")" ]; then   # solo se c'e' ancora il nostro: uno piu' nuovo (aggiornamento) non si ripristina sopra
    cp -p "$PK.btorig" "$PK.new" && mv "$PK.new" "$PK" || return 1
  fi
  rm -f "$PK.btorig"
}

is_loaded() { grep -q "^$1 " /proc/modules; }
running()   { [ -n "$(pidof bluetoothd 2>/dev/null)" ] && [ -d /sys/class/bluetooth/hci0 ]; }
installed() { [ -x "$DEST/bin/bluetoothd" ] && [ -d "$DEST/mod" ]; }
present()   {   # un chip Bluetooth USB sulla porta (classe e0) o un adattatore gia' attivo
  [ -d /sys/class/bluetooth/hci0 ] && return 0
  for f in /sys/bus/usb/devices/*/bInterfaceClass; do [ -r "$f" ] && [ "$(cat "$f")" = e0 ] && return 0; done
  return 1
}

prepare() {   # i percorsi che il launcher di ZyperOS (patchato) cerca: su /tmp, perche' la root e' in sola lettura
  T=/tmp/bt; mkdir -p "$T" || return 1
  for b in bluetoothctl hcitool hciconfig bluealsa-aplay; do
    printf '#!/bin/sh\nLD_LIBRARY_PATH="%s/lib" exec "%s/bin/%s" "$@"\n' "$DEST" "$DEST" "$b" > "$T/$b"; chmod 755 "$T/$b"
  done
  printf '#!/bin/sh\nexec sh "%s/bt.sh" "$@"\n' "$HERE" > "$T/init"; chmod 755 "$T/init"
  ln -sfn /var/lib/bluetooth "$T/bonds"
}

# I legami (cuffie associate) stanno in /var/lib/bluetooth: nella root in sola lettura non esiste e la SD (exFAT) non accetta i due punti
# dei nomi. Per questo e' un'immagine ext4 sulla SD, montata UNA volta sola dall'avvio (boot.sh, nel namespace di launch.sh, che launcher
# e Toolbox ereditano). Chi ferma o riavvia il Bluetooth non smonta mai: il mount e' dell'avvio, non del servizio.
BONDS=/var/lib/bluetooth
varlib() {
  grep -q " /var/lib/bluetooth " /proc/self/mounts && return 0
  IMG="$DEST/state.img"
  if [ ! -f "$IMG" ]; then
    dd if=/dev/zero of="$IMG" bs=1M count=8 2>/dev/null && mke2fs -q -t ext4 -F "$IMG" >/dev/null 2>&1 || { rm -f "$IMG"; return 1; }
  fi
  # /var/lib e' gia' la nostra copia (dopo un port launch.sh stacca ogni immagine su SD, anche la nostra): si rimonta solo l'immagine
  if grep -q " /var/lib tmpfs " /proc/self/mounts && [ -d /var/lib/bluetooth ]; then
    mount -t ext4 -o loop,noatime "$IMG" /var/lib/bluetooth; return
  fi
  V=/tmp/varlib; mkdir -p "$V" || return 1
  for e in /var/lib/*; do
    [ -e "$V/${e##*/}" ] || [ -L "$V/${e##*/}" ] && continue
    if [ -L "$e" ]; then ln -s "$(readlink "$e")" "$V/${e##*/}"; else mkdir -p "$V/${e##*/}"; fi
  done
  mkdir -p "$V/bluetooth" && mount -t ext4 -o loop,noatime "$IMG" "$V/bluetooth" && mount --rbind "$V" /var/lib
}

# codec scelto (file $DEST/codec): sbc | sbcxq | ldac. LDAC si prova per primo, se le cuffie non lo hanno resta SBC
btctl() { LD_LIBRARY_PATH="$DEST/lib" "$DEST/bin/bluetoothctl" "$@"; }
# cuffie "in uso": quella connessa, altrimenti l'ultima usata (file last), altrimenti la prima associata (fidata, con chiave)
bonded() { for d in $BONDS/*/*:*; do [ -d "$d" ] && grep -q '^\[LinkKey\]' "$d/info" 2>/dev/null && grep -q '^Trusted=true' "$d/info" 2>/dev/null && basename "$d"; done; }
devconn() { btctl info "$1" 2>/dev/null | grep -q "Connected: yes"; }
curdev() {
  l=$(cat "$DEST/last" 2>/dev/null)
  if [ -n "$l" ] && bonded | grep -qx "$l"; then
    # se la scelta non e' connessa ma un'altra si' (collegata da ZyperOS), si segue quella, salvo scelta fatta a mano con sinistra/destra
    if ! devconn "$l" && [ ! -e "$DEST/picked" ]; then
      for m in $(bonded); do devconn "$m" && { echo "$m" > "$DEST/last"; echo "$m"; return; }; done
    fi
    echo "$l"; return
  fi
  for m in $(bonded); do devconn "$m" && { echo "$m" > "$DEST/last"; echo "$m"; return; }; done
  bonded | head -1
}
devname() { sed -n 's/^Name=//p' $BONDS/*/"$1"/info 2>/dev/null | head -1; }
startalsa() {
  c=$(cat "$DEST/codec" 2>/dev/null)
  # -c NOME attiva, -c -NOME disattiva: di base sono tutti attivi, quindi si spengono quelli che non servono
  case "$c" in
    ldac) set -- -c LDAC -c AAC ;;
    aac) set -- -c AAC -c -LDAC ;;
    sbcxq) set -- -c -AAC -c -LDAC --sbc-quality=xq ;;
    sbclow) set -- -c -AAC -c -LDAC --sbc-quality=low ;;
    *) set -- -c -AAC -c -LDAC ;;
  esac

  # setsid: se lo avvia la Toolbox (che e' un port) non deve morire quando il port finisce
  LD_LIBRARY_PATH="$DEST/lib" setsid "$DEST/bin/bluealsa" -p a2dp-source "$@" > /dev/null 2>&1 < /dev/null &
}
# Il kernel in uso: puo' caricare i moduli? Solo lettura, circa 1-2 s, il risultato resta in /tmp (il kernel cambia solo con un riavvio).
#   supported   l'Image e' una di quelle provate (kernel.sha256) e i moduli sono per questa versione
#   compatible  Image sconosciuta, ma versione, vermagic e simboli combaciano (kcheck.py): si carica solo dopo la conferma dell'utente
#   unsupported versione diversa o simboli mancanti (KWHY dice quale): non si carica niente
KOK=${BT_KOK:-/mnt/SDCARD/.userdata/r36s/bluetooth-kernel-ok}   # le Image "compatible" che l'utente ha confermato (una sha256 per riga)
kinfo() {   # imposta KS KWHY KSHA
  if [ -f /tmp/bt-kernel-state ]; then KS=$(sed -n 1p /tmp/bt-kernel-state); KWHY=$(sed -n 2p /tmp/bt-kernel-state); KSHA=$(sed -n 3p /tmp/bt-kernel-state); return; fi
  slot=$(sed -n 's/.*zyperos\.slot=\([ab]\).*/\1/p' /proc/cmdline); KS=unknown; KWHY=; KSHA=
  bootm=; mt=
  if grep -q '^/dev/mmcblk0p1 ' /proc/mounts; then bootm=$(sed -n 's#^/dev/mmcblk0p1 \([^ ]*\) .*#\1#p' /proc/mounts | head -1); else mkdir -p /tmp/bt-boot; mount -o ro /dev/mmcblk0p1 /tmp/bt-boot 2>/dev/null && { bootm=/tmp/bt-boot; mt=1; }; fi
  if [ -n "$slot" ] && [ -f "$bootm/$slot/Image" ] && command -v python3 > /dev/null; then
    KSHA=$(sha256sum "$bootm/$slot/Image" | cut -d' ' -f1)
    md="$DEST/mod"; [ -d "$md" ] || md="$SRC/mod"
    res=$(python3 "$HERE/kcheck.py" "$md" "$bootm/$slot/Image" 2>/dev/null)
    ver=$(echo "$res" | sed -n 's/^ver=//p'); sym=$(echo "$res" | sed -n 's/^sym=//p')
    case "$ver" in
      ok) if [ -f "$HERE/kernel.sha256" ] && grep -q "^$KSHA" "$HERE/kernel.sha256"; then KS=supported
          else case "$sym" in
            ok) KS=compatible; KWHY="not tested on this kernel" ;;
            missing:*) KS=unsupported; KWHY="missing in this kernel: ${sym#missing:}" ;;
            *) KS=unknown; KWHY="could not read the kernel symbols" ;;
          esac; fi ;;
      bad:*) KS=unsupported; KWHY="${ver#bad:}" ;;
    esac
  fi
  [ -n "$mt" ] && umount /tmp/bt-boot 2>/dev/null
  [ "$KS" != unknown ] && printf '%s\n%s\n%s\n' "$KS" "$KWHY" "$KSHA" > /tmp/bt-kernel-state
}
kernelstate() { kinfo; echo "$KS"; }
# dopo l'accensione lo stack impiega fino a ~90 s a pubblicare /tmp/zyperos_btsink (menu Audio): finche' c'e' una cuffia abbinata, il Bluetooth e' acceso in ZyperOS e il file manca, il servizio sta "partendo". Dopo 150 s dall'accensione non lo si dice piu': una cuffia spenta non deve restare "Starting" per sempre.
starting() {
  [ -e /tmp/zyperos_btsink ] && return 1
  [ "$(cut -d. -f1 /proc/uptime)" -lt 150 ] || return 1
  grep -qE "^BLUETOOTH=('1'|1)$" "${USERDATA_PATH:-/mnt/SDCARD/.userdata/r36s}/boot.env" 2>/dev/null || return 1
  ls /var/lib/bluetooth/*/*:* > /dev/null 2>&1
}
kok() { kinfo; [ "$KS" = supported ] && return 0; [ "$KS" = compatible ] && [ -n "$KSHA" ] && grep -q "^$KSHA" "$KOK" 2>/dev/null; }

case "$1" in
kernelok) kok; exit $? ;;
kconfirm) kinfo; [ "$KS" = compatible ] || exit 1; grep -q "^$KSHA" "$KOK" 2>/dev/null || echo "$KSHA" >> "$KOK" ;;
codec)
  case "$2" in sbclow|sbc|sbcxq|aac|ldac) echo "$2" > "$DEST/codec" ;; *) exit 1 ;; esac
  if running; then
    WAS=$(curdev); devconn "$WAS" || WAS=
    [ -n "$(pidof bluealsa)" ] && killall bluealsa; for i in 1 2 3 4 5 6 7 8; do [ -z "$(pidof bluealsa)" ] && break; sleep 0.5; done
    # se non si e' chiuso (ha ancora un flusso aperto) lo si ferma di forza: altrimenti il nuovo bluealsa non parte (il nome D-Bus e' preso)
    # e resta in esecuzione quello con il codec vecchio, mentre il file dice quello nuovo
    if [ -n "$(pidof bluealsa)" ]; then killall -9 bluealsa 2>/dev/null; for i in 1 2 3 4 5 6; do [ -z "$(pidof bluealsa)" ] && break; sleep 0.5; done; fi
    startalsa; sleep 1
    # le cuffie che erano connesse si scollegano e si ricollegano col nuovo codec
    if [ -n "$WAS" ]; then
      btctl disconnect "$WAS" > /dev/null 2>&1; sleep 3
      # le cuffie si ricollegano da sole (o lo fa il ciclo di riconnessione): prima si aspetta, poi si chiama connect;
      # connect su cuffie gia' connesse resta appeso fino al timeout e la schermata aspettava per niente
      for i in 1 2 3 4 5 6 7 8; do devconn "$WAS" && break; sleep 1; done
      for i in 1 2 3 4; do
        devconn "$WAS" && break
        timeout 15 sh "$HERE/bt.sh" _c "$WAS"; devconn "$WAS" && break; sleep 3
      done
    fi
  fi
  ;;
playvol)
  # il volume di sistema di ZyperOS (0..20, salvato dal launcher in zyperos.db) sulle cuffie in uso, come fa il launcher (src/btvol.c):
  # volume del flusso A2DP di bluealsa, 0..127 su entrambi i canali. Esce con 1 se non riesce (la Toolbox usa allora un volume basso fisso).
  v=$(sqlite3 -readonly "${USERDATA_PATH:-/mnt/SDCARD/.userdata/r36s}/zyperos.db" "select value from settings where key='volume'" 2>/dev/null)
  case "$v" in ''|*[!0-9]*) exit 1 ;; esac
  [ "$v" -le 20 ] || v=20
  pcm=$(sed -n 1p /tmp/zyperos_btsink 2>/dev/null); case "$pcm" in bt_*) ;; *) exit 1 ;; esac
  n=$(( (v * 127 + 10) / 20 )); val=$(( n * 256 + n ))
  [ "$n" -gt 0 ] || val=$(( 128 * 256 + 128 ))   # livello 0: anche il muto di bluealsa (bit 7 di ogni canale)
  gdbus call --system --dest org.bluealsa --object-path "/org/bluealsa/hci0/dev_${pcm#bt_}/a2dpsrc/sink" \
    --method org.freedesktop.DBus.Properties.Set org.bluealsa.PCM1 Volume "<uint16 $val>" > /dev/null 2>&1 || exit 1
  ;;
connect)
  running || exit 5
  m=$(curdev); [ -n "$m" ] || exit 6
  rm -f "$DEST/picked"
  [ -n "$(pidof bluealsa)" ] || { startalsa; sleep 2; }   # senza bluealsa le cuffie non hanno il profilo audio
  devconn "$m" && exit 0
  for o in $(bonded); do [ "$o" != "$m" ] && devconn "$o" && btctl disconnect "$o" > /dev/null 2>&1; done
  for i in 1 2 3; do timeout 15 sh "$HERE/bt.sh" _c "$m"; devconn "$m" && break; sleep 2; done
  devconn "$m" || exit 7
  ;;
pick)
  # sinistra/destra: la prossima o la precedente fra le cuffie associate
  l=$(curdev); list=$(bonded); [ -n "$list" ] || exit 6
  n=$(echo "$list" | wc -l); i=$(echo "$list" | grep -nx "$l" | head -1 | cut -d: -f1); [ -n "$i" ] || i=1
  if [ "$2" = prev ]; then i=$(( (i + n - 2) % n + 1 )); else i=$(( i % n + 1 )); fi
  echo "$list" | sed -n "${i}p" > "$DEST/last"; : > "$DEST/picked"
  ;;
_c) btctl connect "$2" > /dev/null 2>&1 ;;
disconnect)
  rm -f "$DEST/picked"
  m=$(curdev); [ -n "$m" ] && btctl disconnect "$m" > /dev/null 2>&1
  ;;
varlib) installed && varlib ;;
pkapply) installed && pk_apply ;;
prepare) installed && prepare ;;
status)
  present && echo "module=present" || echo "module=absent"
  installed && echo "driver=installed" || echo "driver=none"
  running && echo "running=on" || echo "running=off"
  if installed; then
    pst=$(python3 "$DEST/patch_launcher.py" status 2>/dev/null | sed -n 's/^state=//p'); hk=$(python3 "$DEST/patch_launcher.py" hook-status 2>/dev/null | sed -n 's/^hook=//p')
    if [ "$pst" = patched ] && [ "$hk" = yes ]; then if starting; then echo "service=starting"; elif running; then echo "service=running"; else echo "service=stopped"; fi; else echo "service=broken"; fi
  else echo "service=none"; fi
  kinfo; echo "kernel=$KS"; echo "kernelwhy=$KWHY"; kok && echo "kernelok=yes" || echo "kernelok=no"
  echo "codec=$(cat "$DEST/codec" 2>/dev/null || echo sbc)"
  if running; then m=$(curdev); if [ -n "$m" ]; then echo "hsname=$(devname "$m")"; devconn "$m" && echo "hs=connected" || echo "hs=disconnected"; fi; fi
  echo "active=$(LD_LIBRARY_PATH="$DEST/lib" "$DEST/bin/bluealsa-aplay" -l 2>/dev/null | sed -n 's/.*A2DP (\([A-Za-z-]*\)[ )].*/\1/p' | head -1)"
  [ -d "$SRC" ] && echo "payload=yes" || echo "payload=no"
  ;;
repair)
  installed || exit 3
  python3 "$DEST/patch_launcher.py" apply >> "$LOG" 2>&1 || exit 8
  python3 "$DEST/patch_launcher.py" hook-apply >> "$LOG" 2>&1 || exit 8
  kok || exit 9
  running || sh "$HERE/bt.sh" start
  ;;
install)
  # un passo alla volta: la Toolbox legge $PROG e mostra il nome del passo; se uno fallisce ci si ferma, si dice quale e si torna come prima (la disinstallazione tiene gli abbinamenti)
  TOT=8
  step() { N=$1; NAME=$2; printf 'step=%s\ntotal=%s\nname=%s\nstate=running\n' "$N" "$TOT" "$NAME" > "$PROG.tmp" && mv "$PROG.tmp" "$PROG"; }
  fail() { printf 'step=%s\ntotal=%s\nname=%s\nstate=error\n' "$N" "$TOT" "$NAME" > "$PROG.tmp" && mv "$PROG.tmp" "$PROG"; [ "$N" -gt 1 ] && BT_QUIET=1 sh "$HERE/bt.sh" uninstall > /dev/null 2>&1; exit "${1:-1}"; }
  step 1 "Checking the kernel"
  kok || fail 9
  step 2 "Copying the driver"
  sh "$HERE/bt.sh" stop
  [ -d "$SRC/bin" ] || { echo "no payload" > "$LOG"; fail 3; }
  mkdir -p "$DEST" || fail 1
  rm -rf "$DEST.new"; mkdir -p "$DEST.new"
  cp -r "$SRC/." "$DEST.new/" || { rm -rf "$DEST.new"; fail 1; }
  chmod 755 "$DEST.new"/bin/* 2>/dev/null
  step 3 "Keeping the paired headsets"
  if [ -f "$DEST/state.img" ]; then cp "$DEST/state.img" "$DEST.new/"; elif [ -f "$KEEP" ]; then cp "$KEEP" "$DEST.new/state.img"; fi    # i dispositivi gia' abbinati restano (anche dopo una disinstallazione: copia in $KEEP)
  step 4 "Installing the scripts"
  rm -rf "$DEST.old"; [ -d "$DEST" ] && mv "$DEST" "$DEST.old"
  for f in bt.sh bt-alsa.sh boot.sh patch_launcher.py kernel.sha256 kcheck.py; do [ -f "$HERE/$f" ] && cp "$HERE/$f" "$DEST.new/$f"; done
  mv "$DEST.new" "$DEST" && rm -rf "$DEST.old" || fail 1
  step 5 "Mounting the pairings"
  prepare; varlib || fail 1
  step 6 "Patching the launcher"
  python3 "$DEST/patch_launcher.py" apply >> "$LOG" 2>&1 || fail 8
  step 7 "Adding the startup hook"
  python3 "$DEST/patch_launcher.py" hook-apply >> "$LOG" 2>&1 || fail 8     # l'avvio automatico (una riga in launch.sh)
  step 8 "Enabling the Bluetooth menus"
  : >> /mnt/SDCARD/.userdata/r36s/.asoundrc   # il file deve esserci gia' quando parte il launcher: ALSA non nota i file creati dopo
  { [ ! -e /mnt/SDCARD/ZyperOS/bt-alsa.sh ] || grep -q "Toolbox (R36S)" /mnt/SDCARD/ZyperOS/bt-alsa.sh; } && { cp "$HERE/bt-alsa.sh" /mnt/SDCARD/ZyperOS/bt-alsa.sh || fail 1; }   # l'audio verso le cuffie (e' di ZyperOS: se c'e' gia', resta il suo)
  pk_apply || fail 1   # il volume dei tasti nelle porte arriva alle cuffie (backup in portkeys.btorig)
  printf 'step=%s\ntotal=%s\nname=%s\nstate=done\n' "$TOT" "$TOT" "Done" > "$PROG.tmp" && mv "$PROG.tmp" "$PROG"
  ;;
uninstall)
  TOT=6
  step() { N=$1; NAME=$2; [ -n "$BT_QUIET" ] || { printf 'step=%s\ntotal=%s\nname=%s\nstate=running\n' "$N" "$TOT" "$NAME" > "$PROG.tmp" && mv "$PROG.tmp" "$PROG"; }; }
  fail() { [ -n "$BT_QUIET" ] || { printf 'step=%s\ntotal=%s\nname=%s\nstate=error\n' "$N" "$TOT" "$NAME" > "$PROG.tmp" && mv "$PROG.tmp" "$PROG"; }; exit "${1:-1}"; }
  step 1 "Stopping Bluetooth"
  sh "$HERE/bt.sh" stop
  step 2 "Keeping the paired headsets"
  umount /var/lib/bluetooth 2>/dev/null; umount /tmp/varlib/bluetooth 2>/dev/null   # solo qui: la disinstallazione toglie anche l'immagine
  [ -f "$DEST/state.img" ] && { cp "$DEST/state.img" "$KEEP.tmp" && mv "$KEEP.tmp" "$KEEP" || fail 1; }   # i dispositivi abbinati si tengono: una nuova installazione li ritrova
  step 3 "Restoring the launcher"
  python3 "$HERE/patch_launcher.py" revert > /dev/null 2>&1 || python3 "$HERE/patch_launcher.py" status 2>/dev/null | grep -q "state=stock" || fail 8
  pk_revert || fail 1   # il portkeys di ZyperOS torna com'era
  step 4 "Removing the startup hook"
  python3 "$HERE/patch_launcher.py" hook-revert > /dev/null 2>&1; grep -q "bluetooth/boot.sh" /mnt/SDCARD/ZyperOS/launch.sh 2>/dev/null && fail 8
  step 5 "Removing the driver files"
  rm -rf "$DEST" "$DEST.new" "$DEST.old" || fail 1
  step 6 "Cleaning up"
  rm -rf /tmp/bt "$KOK" /tmp/bt-kernel-state
  grep -q "Toolbox (R36S)" /mnt/SDCARD/ZyperOS/bt-alsa.sh 2>/dev/null && rm -f /mnt/SDCARD/ZyperOS/bt-alsa.sh
  [ -n "$BT_QUIET" ] || { printf 'step=%s\ntotal=%s\nname=%s\nstate=done\n' "$TOT" "$TOT" "Done" > "$PROG.tmp" && mv "$PROG.tmp" "$PROG"; }
  ;;
start)
  installed || { echo "not installed" > "$LOG"; exit 3; }
  : > "$LOG"
  kok || { echo "kernel not accepted ($KS: $KWHY): nothing loaded" > "$LOG"; exit 9; }
  prepare
  echo -n "$DEST/firmware" > /sys/module/firmware_class/parameters/path 2>> "$LOG"
  for m in $MODS; do
    is_loaded "$m" && continue
    f=$(find "$DEST/mod" -name "$m.ko" | head -1)
    [ -n "$f" ] || continue
    insmod "$f" >> "$LOG" 2>&1 || { echo "insmod $m failed" >> "$LOG"; dmesg | tail -3 >> "$LOG"; exit 2; }
  done
  varlib || echo "varlib failed" >> "$LOG"
  export LD_LIBRARY_PATH="$DEST/lib"
  mkdir -p /run/dbus
  [ -z "$(pidof dbus-daemon)" ] && rm -f /run/dbus/system_bus_socket   # resto di un bus morto
  [ -S /run/dbus/system_bus_socket ] || { setsid dbus-daemon --config-file="$DEST/system-bt.conf" --nofork --nopidfile > /dev/null 2>&1 < /dev/null & }
  for i in 1 2 3 4 5 6 7 8 9 10; do [ -S /run/dbus/system_bus_socket ] && break; sleep 0.3; done
  for i in $(seq 1 30); do [ -d /sys/class/bluetooth/hci0 ] && break; sleep 0.3; done
  [ -d /sys/class/bluetooth/hci0 ] || { echo "no hci0" >> "$LOG"; exit 4; }
  [ -n "$(pidof bluetoothd)" ] || setsid "$DEST/bin/bluetoothd" -n > /dev/null 2>&1 < /dev/null &
  sleep 1.5
  "$DEST/bin/hciconfig" hci0 up 2>> "$LOG"
  "$DEST/bin/bluetoothctl" power on > /dev/null 2>&1
  [ -n "$(pidof bluealsa)" ] || startalsa
  [ -f "$HERE/bt-alsa.sh" ] && (. "$HERE/bt-alsa.sh"; USERDATA_PATH=${USERDATA_PATH:-/mnt/SDCARD/.userdata/r36s}; bt_write_asoundrc)   # ALSA deve conoscere le cuffie salvate

  sleep 1
  running || exit 5
  ;;
stop)
  for n in bluealsa bluetoothd; do
    killall $n 2>/dev/null
    for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do [ -z "$(pidof $n)" ] && break; sleep 0.2; done
    [ -n "$(pidof $n)" ] && killall -9 $n 2>/dev/null
  done
  # il bus D-Bus parte solo se non c'era: lo spegniamo solo se e' il nostro
  [ -f "$DEST/system-bt.conf" ] && pkill -f "dbus-daemon --config-file=$DEST/system-bt.conf" 2>/dev/null
  sleep 0.3
  # il kernel non scarica i moduli (niente rmmod): resta il driver in memoria, ma il chip viene spento
  [ -x "$DEST/bin/hciconfig" ] && LD_LIBRARY_PATH="$DEST/lib" "$DEST/bin/hciconfig" hci0 down 2>/dev/null
  rm -f /run/dbus/system_bus_socket
  ;;
*) echo "usage: $0 status|install|uninstall|start|stop|prepare" >&2; exit 1 ;;
esac
exit 0
