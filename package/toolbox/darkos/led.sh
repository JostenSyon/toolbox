#!/bin/sh
# Toolbox su dArkOSen: tiene il colore del LED scelto, con le copie che il sistema ha gia' (come "Change LED to Red/Green").
# Il servizio batt_led resta: continua a far lampeggiare con la batteria scarica, col colore scelto.
#   led.sh red|green
B=${LED_BIN:-/usr/local/bin}
case "$1" in red|green) c=$1 ;; *) echo "usage: led.sh red|green" >&2; exit 2 ;; esac
for f in batt_life_warning.py fix_power_led; do [ -f "$B/$f.$c" ] || { echo "the system has no $f.$c"; exit 3; }; done
for f in batt_life_warning.py fix_power_led; do
  cp -p "$B/$f.$c" "$B/$f.new" && mv "$B/$f.new" "$B/$f" || { rm -f "$B/$f.new"; exit 1; }
done
systemctl restart batt_led > /dev/null 2>&1 || exit 1
