#!/bin/sh
# Toolbox, pagina Services: cosa gira ORA. Solo lettura (check); restart riavvia un servizio NOSTRO con gli script che ci sono gia'.
#   services.sh check            -> chiave=valore
#   services.sh restart bt|reg   -> bt.sh stop + start  /  pulso36-registro-sd stop + start
# Prove senza console: USERDATA_PATH=cartella, SV_SWAPS=file al posto di /proc/swaps, un pidof finto nel PATH.
APP=$(cd "$(dirname "$0")" && pwd)
if [ -z "$USERDATA_PATH" ]; then
  USERDATA_PATH=/mnt/SDCARD/.userdata/r36s
  for d in /mnt/SDCARD/.userdata/*/; do [ -f "${d}boot.env" ] && { USERDATA_PATH=${d%/}; break; }; done
fi
export USERDATA_PATH
UD=${PULSO_UD:-$USERDATA_PATH/pulso36}
BTD=$USERDATA_PATH/bluetooth
up() { [ -n "$(pidof "$1" 2> /dev/null)" ]; }
now() { date +%s; }
mtime() { stat -c %Y "$1" 2> /dev/null || stat -f %m "$1" 2> /dev/null || date -r "$1" +%s 2> /dev/null; }   # la consola (busybox) no tiene stat: date -r

case "$1" in
  check)
    # Bluetooth: bluetoothd + bluealsa + el chip (hci0); "want" = ZyperOS lo tiene encendido (BLUETOOTH=1 en boot.env)
    if [ ! -x "$BTD/bin/bluetoothd" ]; then echo "bt=none"
    elif up bluetoothd && up bluealsa && [ -d /sys/class/bluetooth/hci0 -o -n "$SV_FAKE_HCI" ]; then echo "bt=running"
    elif up bluetoothd || up bluealsa; then echo "bt=partial"
    else echo "bt=stopped"; fi
    grep -qE "^BLUETOOTH=('1'|1)$" "$USERDATA_PATH/boot.env" 2> /dev/null && echo "btwant=1" || echo "btwant=0"
    # registro de bateria: el proceso (pulso36-registro-sd status) y la ultima linea del CSV (el archivo se toca cada minuto)
    if [ ! -f "$UD/pulso36-registro-sd" ] || [ ! -f "$UD/registro.conf" ]; then echo "reg=none"
    else
      want=0; [ -e "$UD/registro.on" ] && want=1
      if sh "$UD/pulso36-registro-sd" status > /dev/null 2>&1; then
        dir=$(sed -n 's/^DIR=//p' "$UD/registro.conf" | tail -1); f=$(ls -t "$dir"/registro-*.csv 2> /dev/null | head -1)
        if [ -n "$f" ]; then m=$(mtime "$f"); if [ -n "$m" ]; then age=$(( $(now) - m )); [ "$age" -lt 0 ] && age=0; else age=99999; fi; else age=99999; fi
        # primer minuto: el registro escribe su primera linea a los 60 s; sesion.txt (la escribe al arrancar) dice cuando empezo
        boot=0; ses=$(mtime "$dir/sesion.txt"); [ -n "$ses" ] && [ "$(( $(now) - ses ))" -ge 0 ] && [ "$(( $(now) - ses ))" -lt 150 ] && boot=1
        echo "regage=$age"; if [ "$age" -le 90 ]; then echo "reg=running"; elif [ "$boot" = 1 ] && [ "$(sed -n 1p "$dir/sesion.txt" 2> /dev/null)" = encendida ]; then echo "reg=booting"; else echo "reg=stuck"; fi
      elif [ "$want" = 1 ]; then echo "reg=dead"; else echo "reg=off"; fi
    fi
    # Wi-Fi: estado detallado (la pagina lo muestra bajo Bluetooth) y servicio roam propio
    WRD=$USERDATA_PATH/toolbox-wifi-roam
    if [ -d /sys/class/net/wlan0 ] && command -v wpa_cli > /dev/null 2>&1; then
      wst=$(wpa_cli -i wlan0 status 2> /dev/null)
      if echo "$wst" | grep -q '^wpa_state=COMPLETED'; then
        echo "wifi=connected"
        echo "wifissid=$(echo "$wst" | sed -n 's/^ssid=//p')"
        echo "wifibssid=$(echo "$wst" | sed -n 's/^bssid=//p')"
        echo "wififreq=$(echo "$wst" | sed -n 's/^freq=//p')"
        echo "wifiip=$(echo "$wst" | sed -n 's/^ip_address=//p')"
        dbm=$(wpa_cli -i wlan0 signal_poll 2> /dev/null | sed -n 's/^RSSI=//p')
        case "$dbm" in -[0-9]*) echo "wifidbm=$dbm" ;; esac
      elif echo "$wst" | grep -q '^wpa_state='; then echo "wifi=disconnected"; else echo "wifi=off"; fi
    else echo "wifi=off"; fi
    # modulo / driver / kernel (pagina Wi-Fi)
    wmod=""; wdrv=unloaded
    if [ -d /sys/class/net/wlan0 ]; then
      wdrvlink=$(readlink /sys/class/net/wlan0/device/driver 2> /dev/null)
      [ -n "$wdrvlink" ] || wdrvlink=$(readlink /sys/class/net/wlan0/driver 2> /dev/null)
      wmod=$(basename "$wdrvlink" 2> /dev/null)
      [ -n "$wmod" ] && wdrv=loaded
    fi
    if [ -z "$wmod" ]; then
      for m in brcmfmac bcmdhd rtl8xxxu rtw88_8723ds rtw88_8821cs rtw88_8822cs xr829 aic8800 mt76x0u mt7921u; do [ -d "/sys/module/$m" ] && { wmod=$m; break; }; done
    fi
    echo "wifimod=$wmod"; echo "wifidrv=$wdrv"
    wchip=$wmod
    if [ -d /sys/class/net/wlan0/device ]; then
      case "$(cat /sys/class/net/wlan0/device/../idVendor 2> /dev/null):$(cat /sys/class/net/wlan0/device/../idProduct 2> /dev/null)" in
        0bda:b720) wchip="Realtek RTL8723BU" ;;
        0bda:c820) wchip="Realtek RTL8821CU" ;;
        0bda:b703) wchip="Realtek RTL8188EUS" ;;
      esac
    fi
    echo "wifichip=$wchip"
    wkern=unknown
    if [ -n "$wmod" ]; then
      if [ "$wdrv" = loaded ]; then wkern=tested;   # gira su questo kernel: provato, non solo compatibile
      elif [ -d "/sys/module/$wmod" ] || find "/lib/modules/$(uname -r)" -name "$wmod.ko*" 2> /dev/null | grep -q .; then wkern=supported; else wkern=unsupported; fi
    fi
    echo "wifikern=$wkern"
    echo "wifipid=$(pidof wpa_supplicant 2> /dev/null | cut -d' ' -f1)"
    if [ -f "$WRD/wifi-roam.sh" ]; then
      rp=$(cat /tmp/toolbox-wifiroam.pid 2> /dev/null)
      if [ -n "$rp" ] && kill -0 "$rp" 2> /dev/null && { [ ! -r "/proc/$rp/cmdline" ] || grep -q wifi-roam "/proc/$rp/cmdline"; }; then echo "roam=running"; else echo "roam=stopped"; fi
    else echo "roam=none"; fi
    rt=$(sed -n 's/^THR=//p' "$WRD/roam.conf" 2> /dev/null | tail -1)
    case "$rt" in -[0-9]*) ;; *) rt=-78 ;; esac; echo "roamthr=$rt"
    WWD=$USERDATA_PATH/toolbox-wifi-watch
    if [ -f "$WWD/wifi-watch.sh" ]; then
      wp=$(cat /tmp/toolbox-wifiwatch.pid 2> /dev/null)
      if [ -n "$wp" ] && kill -0 "$wp" 2> /dev/null && { [ ! -r "/proc/$wp/cmdline" ] || grep -q wifi-watch "/proc/$wp/cmdline"; }; then echo "watch=running"; else echo "watch=stopped"; fi
      wl=$(tail -1 "$WWD/watch.log" 2> /dev/null); [ -n "$wl" ] && echo "watchlog=$wl"
    else echo "watch=none"; fi
    # servicios nativos de ZyperOS (los comprobo la sesion principal en la consola)
    for p in wpa_supplicant hwdog jackswitch dropbear; do up $p && echo "sys_$p=1" || echo "sys_$p=0"; done
    grep -q '^/dev/zram0 ' "${SV_SWAPS:-/proc/swaps}" 2> /dev/null && echo "sys_zram=1" || echo "sys_zram=0"
    # Turbo CPU (turbo.sh): off|on|cooling|starting|stopped|none
    TB=$USERDATA_PATH/toolbox-turbo
    B=${TB_BOOST:-/sys/devices/system/cpu/cpufreq/boost}
    p=$(cat "${TB_PID:-/tmp/toolbox-turbo.pid}" 2> /dev/null)
    if [ ! -f "$B" ]; then echo turbo=none
    elif [ ! -f "$TB/on" ]; then echo turbo=off
    elif [ -z "$p" ] || ! kill -0 "$p" 2> /dev/null; then echo turbo=stopped
    elif [ "$(cat "$B")" = 1 ]; then echo turbo=on
    elif tail -n 1 "$TB/turbo.log" 2> /dev/null | grep -qE 'paused|turbo hot'; then echo turbo=cooling
    else echo turbo=starting; fi
    exit 0
    ;;
  restart)
    case "$2" in
      bt) [ -f "$APP/bt/bt.sh" ] || exit 3; sh "$APP/bt/bt.sh" stop > /dev/null 2>&1; sh "$APP/bt/bt.sh" start > /dev/null 2>&1; exit $? ;;
      reg) [ -f "$UD/pulso36-registro-sd" ] || exit 3; sh "$UD/pulso36-registro-sd" stop > /dev/null 2>&1; sh "$UD/pulso36-registro-sd" start > /dev/null 2>&1; exit $? ;;
      roam) WRD=$USERDATA_PATH/toolbox-wifi-roam; [ -f "$WRD/wifi-roam.sh" ] || exit 3; sh "$WRD/wifi-roam.sh" stop > /dev/null 2>&1; sh "$WRD/wifi-roam.sh" start > /dev/null 2>&1 && echo "Wi-Fi roam restarted." || exit 1 ;;
      watch) WWD=$USERDATA_PATH/toolbox-wifi-watch; [ -f "$WWD/wifi-watch.sh" ] || exit 3; sh "$WWD/wifi-watch.sh" stop > /dev/null 2>&1; sh "$WWD/wifi-watch.sh" start > /dev/null 2>&1 && echo "Wi-Fi watch restarted." || exit 1 ;;
      turbo) [ -f "$USERDATA_PATH/toolbox-turbo/on" ] || exit 3; sh "$APP/turbo.sh" install > /dev/null 2>&1 && echo "Turbo CPU restarted." || exit 1 ;;   # install: ricopia lo script e riparte
      *) exit 2 ;;
    esac ;;
  turbo-toggle)
    if [ -f "$USERDATA_PATH/toolbox-turbo/on" ]; then sh "$APP/turbo.sh" remove > /dev/null 2>&1 || exit 3; printf 'Turbo off.\nNormal CPU speed again.\n'
    else sh "$APP/turbo.sh" install > /dev/null 2>&1 || exit 3; printf 'Turbo on.\nIt starts with the console.\n'; fi ;;
  wifiscan)
    command -v wpa_cli > /dev/null 2>&1 || exit 3
    wpa_cli -i wlan0 scan > /dev/null 2>&1; sleep 3
    wpa_cli -i wlan0 scan_results 2> /dev/null ;;
  roam-toggle)
    WRD=$USERDATA_PATH/toolbox-wifi-roam
    if [ -f "$WRD/wifi-roam.sh" ]; then sh "$WRD/wifi-roam.sh" remove > /dev/null 2>&1; echo "Wi-Fi roam off."
    elif sh "$APP/wifi-roam.sh" install > /dev/null 2>&1; then printf 'Wi-Fi roam on.\nIt starts with the console.\n'; else echo "Could not turn Wi-Fi roam on."; exit 1; fi ;;
  watch-toggle)
    WWD=$USERDATA_PATH/toolbox-wifi-watch
    if [ -f "$WWD/wifi-watch.sh" ]; then sh "$WWD/wifi-watch.sh" remove > /dev/null 2>&1; echo "Wi-Fi watch off."
    elif sh "$APP/wifi-watch.sh" install > /dev/null 2>&1; then printf 'Wi-Fi watch on.\nIt starts with the console.\n'; else echo "Could not turn Wi-Fi watch on."; exit 1; fi ;;
  roam-thr)
    WRD=$USERDATA_PATH/toolbox-wifi-roam; mkdir -p "$WRD" 2> /dev/null
    case "$2" in -[0-9]*) printf 'THR=%s\n' "$2" > "$WRD/roam.conf.tmp" && mv "$WRD/roam.conf.tmp" "$WRD/roam.conf" && echo "roamthr=$2" ;; *) exit 2 ;; esac ;;
  *) echo "usage: services.sh check | restart bt|reg" >&2; exit 2 ;;
esac
