#!/bin/sh
# Toolbox Bluetooth: chiamato da launch.sh a ogni avvio, prima del launcher (con timeout).
# Controlla il kernel, rimette la patch al launcher (e il portkeys del volume) se un aggiornamento l'ha tolta, prepara /tmp/bt e,
# se in ZyperOS il Bluetooth era acceso, lo avvia in secondo piano.
D=/mnt/SDCARD/.userdata/r36s/bluetooth
LOG=/tmp/toolbox-bt-boot.log
USERDATA_PATH=${USERDATA_PATH:-/mnt/SDCARD/.userdata/r36s}
[ -x "$D/bin/bluetoothd" ] || exit 0
# dopo un port (launch.sh stacca le immagini su SD, anche quella dei legami): solo si rimonta, nient'altro
if [ "$1" = remount ]; then sh "$D/bt.sh" varlib >> /tmp/toolbox-bt-boot.log 2>&1; exit 0; fi
echo "boot $(date +%H:%M:%S) kernel $(uname -r)" > "$LOG"
if ! sh "$D/bt.sh" kernelok; then   # solo un kernel provato, o uno compatibile che l'utente ha confermato
  echo "kernel $(uname -r): not accepted for the Bluetooth driver ($(sed -n 1,2p /tmp/bt-kernel-state | tr '\n' ' ')), nothing loaded" >> "$LOG"; exit 0
fi
# la patch del menu Bluetooth del launcher: se manca (aggiornamento), si rimette prima che parta
python3 "$D/patch_launcher.py" status 2>/dev/null | grep -q "state=patched" || python3 "$D/patch_launcher.py" apply >> "$LOG" 2>&1
sh "$D/bt.sh" pkapply >> "$LOG" 2>&1     # il portkeys che segue il volume nelle porte, se un ripristino della scheda ha rimesso quello di ZyperOS
sh "$D/bt.sh" prepare >> "$LOG" 2>&1
sh "$D/bt.sh" varlib >> "$LOG" 2>&1      # unico mount dei legami (immagine ext4 su /var/lib/bluetooth), qui nel namespace di launch.sh
. "$D/bt-alsa.sh" && USERDATA_PATH=$USERDATA_PATH bt_write_asoundrc   # ALSA deve conoscere le cuffie gia' abbinate
# il resto in secondo piano, solo se il Bluetooth era acceso nel menu di ZyperOS
if grep -qE "^BLUETOOTH=('1'|1)$" "$USERDATA_PATH/boot.env" 2>/dev/null; then
  USERDATA_PATH=$USERDATA_PATH setsid sh -c '
    sh "'$D'/bt.sh" start >> "'$LOG'" 2>&1 && { . "'$D'/bt-alsa.sh"; bt_reconnect; }' > /dev/null 2>&1 < /dev/null &
fi
exit 0
