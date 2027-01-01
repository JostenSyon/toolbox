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
# console appena accesa: i servizi non hanno ancora scritto o non sono ancora partiti, non sono "bloccati"
# dArkOS: SSH e' il servizio ssh/sshd di systemd (anche solo in ascolto con ssh.socket), non solo il processo
ssh_on() { up sshd || up sshd-session || up dropbear && return 0; for s in ssh sshd ssh.socket; do systemctl is-active --quiet $s 2> /dev/null && return 0; done; return 1; }
just_booted() { u=$(cut -d. -f1 "${SV_UPTIME:-/proc/uptime}" 2> /dev/null); [ "${u:-9999}" -lt 180 ]; }
now() { date +%s; }
mtime() { stat -c %Y "$1" 2> /dev/null || stat -f %m "$1" 2> /dev/null || date -r "$1" +%s 2> /dev/null; }   # la consola (busybox) no tiene stat: date -r

case "$1" in
  zyoc) shift; exec sh "$(dirname "$0")/zyperos/oc.sh" "$@" ;;   # ZyperOS, Unlock frequencies
  check)
    bs=0
    # Bluetooth: bluetoothd + bluealsa + el chip (hci0); "want" = ZyperOS lo tiene encendido (BLUETOOTH=1 en boot.env)
    if [ "$TOOLBOX_OS" = darkos ]; then   # i servizi di darkos/bt.sh
      if [ ! -f "${BT_LIB:-/usr/local/lib/toolbox-bt}/installed" ]; then echo "bt=none"
      elif systemctl is-active --quiet bluetooth && systemctl is-active --quiet toolbox-bluealsa; then echo "bt=running"
      elif systemctl is-active --quiet toolbox-bluealsa; then echo "bt=partial"
      else bs=1; echo "bt=stopped"; fi
    elif [ ! -x "$BTD/bin/bluetoothd" ]; then echo "bt=none"
    elif up bluetoothd && up bluealsa && [ -d /sys/class/bluetooth/hci0 -o -n "$SV_FAKE_HCI" ]; then echo "bt=running"
    elif up bluetoothd || up bluealsa; then echo "bt=partial"
    else bs=1; echo "bt=stopped"; fi
    if [ "$TOOLBOX_OS" = darkos ]; then systemctl is-enabled --quiet toolbox-bluealsa 2> /dev/null && echo "btwant=1" || echo "btwant=0"
    else grep -qE "^BLUETOOTH=('1'|1)$" "$USERDATA_PATH/boot.env" 2> /dev/null && echo "btwant=1" || echo "btwant=0"; fi
    [ "$bs" = 1 ] && just_booted && echo "bt=starting"   # la pagina lo mostra solo se e' acceso
    # registro de bateria: el proceso (pulso36-registro-sd status) y la ultima linea del CSV (el archivo se toca cada minuto)
    if [ ! -f "$UD/pulso36-registro-sd" ] || [ ! -f "$UD/registro.conf" ]; then echo "reg=none"
    else
      want=0; [ -e "$UD/registro.on" ] && want=1
      if sh "$UD/pulso36-registro-sd" status > /dev/null 2>&1; then
        dir=$(sed -n 's/^DIR=//p' "$UD/registro.conf" | tail -1); f=$(ls -t "$dir"/registro-*.csv 2> /dev/null | head -1)
        if [ -n "$f" ]; then m=$(mtime "$f"); if [ -n "$m" ]; then age=$(( $(now) - m )); [ "$age" -lt 0 ] && age=0; else age=99999; fi; else age=99999; fi
        # primer minuto: el registro escribe su primera linea a los 60 s; sesion.txt (la escribe al arrancar) dice cuando empezo
        boot=0; ses=$(mtime "$dir/sesion.txt"); [ -n "$ses" ] && [ "$(( $(now) - ses ))" -ge 0 ] && [ "$(( $(now) - ses ))" -lt 150 ] && boot=1
        echo "regage=$age"; if [ "$age" -le 90 ]; then echo "reg=running"; elif [ "$boot" = 1 ] && [ "$(sed -n 1p "$dir/sesion.txt" 2> /dev/null)" = encendida ]; then echo "reg=booting"; elif just_booted; then echo "reg=booting"; else echo "reg=stuck"; fi
      elif [ "$want" = 1 ]; then if just_booted; then echo "reg=booting"; else echo "reg=dead"; fi; else echo "reg=off"; fi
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
    if [ "$TOOLBOX_OS" = darkos ]; then   # servizi di sistema: stesse chiavi di ZyperOS, il posto dei suoi demoni lo prendono NetworkManager e i tasti (ogage)
      systemctl is-active --quiet NetworkManager 2> /dev/null && echo "sys_hwdog=1"
      up ogage && echo "sys_jackswitch=1"
      up smbd && echo "sys_samba=1"
      up filebrowser && echo "sys_filebrowser=1"
      systemctl is-enabled --quiet remote-autostart 2> /dev/null && echo "remoteboot=1"
      set -- wpa_supplicant dropbear
    else set -- wpa_supplicant hwdog jackswitch dropbear; fi
    for p; do
      if [ "$p" = dropbear ] && [ "$TOOLBOX_OS" = darkos ]; then ssh_on && echo "sys_$p=1" || echo "sys_$p=0"; else up $p && echo "sys_$p=1" || echo "sys_$p=0"; fi
    done
    grep -q '^/dev/zram0 ' "${SV_SWAPS:-/proc/swaps}" 2> /dev/null && echo "sys_zram=1" || echo "sys_zram=0"
    # Turbo CPU (turbo.sh): off|on|cooling|starting|stopped|none
    TB=$USERDATA_PATH/toolbox-turbo
    B=${TB_BOOST:-/sys/devices/system/cpu/cpufreq/boost}
    p=$(cat "${TB_PID:-/tmp/toolbox-turbo.pid}" 2> /dev/null)
    if [ "$TOOLBOX_OS" = darkos ]; then   # niente boost: conta il limite in scaling_max_freq (turbo.sh)
      P=$(dirname "$B")/policy0; has=0; fast=0
      grep -qw 1416000 "$P/scaling_available_frequencies" 2> /dev/null && has=1
      lv=$(cat "$TB/level" 2> /dev/null); case $lv in 1416000|1464000|1512000) ;; *) lv=1416000 ;; esac
      [ "$(cat "$P/scaling_max_freq" 2> /dev/null || echo 0)" -ge "$lv" ] && fast=1
      l=; for f in 1416000 1464000 1512000; do grep -qw $f "$P/scaling_available_frequencies" 2> /dev/null && l="$l ${f%000}"; done
      echo "turbolvl=${lv%000}"; echo "turbolvls=${l# }"
      # le velocita' di serie: turbo.sh le salva prima di accendersi; se non l'ha mai fatto, sono quelle di adesso
      v=$(cat "$TB/base" 2> /dev/null || cat "$P/scaling_max_freq" 2> /dev/null); echo "cpubase=${v%000}"
      v=$(cat "$TB/gpubase" 2> /dev/null || cat "${TB_GPU:-/sys/class/devfreq/ff400000.gpu}/max_freq" 2> /dev/null); echo "gpubase=${v%000000}"
      v=$(cat "$TB/rambase" 2> /dev/null || cat "${TB_RAM:-/sys/class/devfreq/dmc}/max_freq" 2> /dev/null); echo "rambase=${v%000000}"
      G=${TB_GPU:-/sys/class/devfreq/ff400000.gpu}
      if grep -qw 520000000 "$G/available_frequencies" 2> /dev/null && grep -qw 600000000 "$G/available_frequencies"; then
        gl=$(cat "$TB/gpu" 2> /dev/null); [ "$gl" = 600000000 ] || gl=520000000; echo "gpulvl=${gl%000000}"
      fi
      R=${TB_RAM:-/sys/class/devfreq/dmc}
      if grep -qw 928000000 "$R/available_frequencies" 2> /dev/null; then
        rl=$(cat "$TB/ram" 2> /dev/null); [ "$rl" = 928000000 ] || rl=786000000; echo "ramlvl=${rl%000000}"
      fi
      [ -f "$APP/darkos/ramoc.sh" ] && sh "$APP/darkos/ramoc.sh" status 2> /dev/null | sed 's/^state=/ramoc=/;s/^bak=/ramocbak=/'
    else
      has=0; [ -f "$B" ] && has=1; fast=0; [ "$(cat "$B" 2> /dev/null)" = 1 ] && fast=1
    fi
    if [ "$has" = 0 ]; then echo turbo=none
    elif [ ! -f "$TB/on" ]; then echo turbo=off
    elif [ -z "$p" ] || ! kill -0 "$p" 2> /dev/null; then if just_booted; then echo turbo=starting; else echo turbo=stopped; fi
    elif [ "$fast" = 1 ]; then echo turbo=on
    elif tail -n 1 "$TB/turbo.log" 2> /dev/null | grep -qE 'paused|turbo hot'; then echo turbo=cooling
    else echo turbo=starting; fi
    exit 0
    ;;
  restart)
    case "$2" in
      bt) [ -f "$APP/bt/bt.sh" ] || exit 3; sh "$APP/bt/bt.sh" stop > /dev/null 2>&1; sh "$APP/bt/bt.sh" start > /dev/null 2>&1; exit $? ;;
      reg) [ -f "$UD/pulso36-registro-sd" ] || exit 3; sh "$UD/pulso36-registro-sd" stop > /dev/null 2>&1; sh "$UD/pulso36-registro-sd" start > /dev/null 2>&1; exit $? ;;
      roam) WRD=$USERDATA_PATH/toolbox-wifi-roam; [ -f "$WRD/wifi-roam.sh" ] || exit 3; R=$WRD/wifi-roam.sh; [ "$TOOLBOX_OS" = darkos ] && R=$APP/wifi-roam.sh; sh "$R" stop > /dev/null 2>&1; sh "$R" start > /dev/null 2>&1 && echo "Wi-Fi roam restarted." || exit 1 ;;
      watch) WWD=$USERDATA_PATH/toolbox-wifi-watch; [ -f "$WWD/wifi-watch.sh" ] || exit 3; R=$WWD/wifi-watch.sh; [ "$TOOLBOX_OS" = darkos ] && R=$APP/wifi-watch.sh; sh "$R" stop > /dev/null 2>&1; sh "$R" start > /dev/null 2>&1 && echo "Wi-Fi watch restarted." || exit 1 ;;
      turbo) [ -f "$USERDATA_PATH/toolbox-turbo/on" ] || exit 3; sh "$APP/turbo.sh" install > /dev/null 2>&1 && echo "Turbo boost restarted." || exit 1 ;;   # install: ricopia lo script e riparte
      *) exit 2 ;;
    esac ;;
  turbo-level)
    sh "$APP/turbo.sh" level "$2" > /dev/null 2>&1 || exit 3; printf 'Turbo boost up to %s MHz.\n' "${2%000}" ;;
  turbo-gpu)
    sh "$APP/turbo.sh" gpu "$2" > /dev/null 2>&1 || exit 3; printf 'GPU up to %s MHz.\n' "${2%000000}" ;;
  turbo-ram)
    sh "$APP/turbo.sh" ram "$2" > /dev/null 2>&1 || exit 3; printf 'RAM up to %s MHz.\n' "${2%000000}" ;;
  ramoc)
    [ "$TOOLBOX_OS" = darkos ] || exit 2
    case "$2" in add|remove|restore) ;; *) exit 2 ;; esac
    out=$(sh "$APP/darkos/ramoc.sh" "$2" 2> /dev/null) || { printf '%s\n' "$out" | tail -n 1; exit 3; }
    if [ "$2" = restore ]; then   # anche le velocita' scelte in Frequencies tornano quelle di partenza
      rm -f "$USERDATA_PATH/toolbox-turbo/level" "$USERDATA_PATH/toolbox-turbo/gpu" "$USERDATA_PATH/toolbox-turbo/ram"
      [ -f "$USERDATA_PATH/toolbox-turbo/on" ] && sh "$APP/turbo.sh" install > /dev/null 2>&1
    fi
    echo "Done. Restart the console." ;;
  turbo-toggle)
    if [ -f "$USERDATA_PATH/toolbox-turbo/on" ]; then sh "$APP/turbo.sh" remove > /dev/null 2>&1 || exit 3; printf 'Turbo boost off.\nNormal CPU speed again.\n'
    else sh "$APP/turbo.sh" install > /dev/null 2>&1 || exit 3; printf 'Turbo boost on.\nIt starts with the console.\n'; fi ;;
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
