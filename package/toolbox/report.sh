#!/bin/sh
# Toolbox, About: device report (so we can learn about consoles we do not know). Read only; nothing is sent anywhere.
#   report.sh make    -> writes "report/Device report YYYY-MM-DD HH.MM.txt" next to this script's folder, prints "report/<name>"
#   report.sh print   -> same text on stdout (tests)
# POSIX sh + busybox: every command may be missing, slow ones get a short timeout.
# PRIVACY: the whole text goes through san() before it is written. No Wi-Fi names, passwords, MAC (only the vendor part stays),
# IP addresses, serial numbers, host or user names. The sources are never copied whole: only the lines listed below.
# Tests: R_SYS, R_PROC, R_ETC (fake /sys, /proc, /etc), R_SD (SD card), R_PORTS (Roms/Ports), TOOLBOX_BOOT (folder with r36s-boot.txt), USERDATA_PATH, PATH with fake commands.
APP=$(cd "$(dirname "$0")" && pwd)
SYS=${R_SYS:-/sys}; PRC=${R_PROC:-/proc}; ETC=${R_ETC:-/etc}; SD=${R_SD:-/mnt/SDCARD}; PORTS=${R_PORTS:-/mnt/SDCARD/Roms/Ports}
if [ -z "$USERDATA_PATH" ]; then
  USERDATA_PATH=/mnt/SDCARD/.userdata/r36s
  for d in /mnt/SDCARD/.userdata/*/; do [ -f "${d}boot.env" ] && { USERDATA_PATH=${d%/}; break; }; done
fi
export USERDATA_PATH
OUT=$APP/report

# a command that is slow or stuck must not hang the report
to() { if command -v timeout > /dev/null 2>&1; then timeout 6 "$@" 2> /dev/null; else "$@" 2> /dev/null; fi; }
rd() { [ -r "$1" ] && tr '\0' ' ' < "$1" 2> /dev/null | sed 's/ *$//'; }
sec() { printf '\n== %s ==\n' "$1"; }
kv() { printf '%s: %s\n' "$1" "$2"; }

# ---- privacy filter: every line of the report passes here ----
HOSTN=$(cat "$PRC/sys/kernel/hostname" 2> /dev/null; hostname 2> /dev/null)
san() {
  hn=$(printf '%s\n' "$HOSTN" | sed -n '1p' | sed 's/[^A-Za-z0-9_.-]//g')
  # the default host names of these consoles are not personal (and are part of useful names: r36s-boot.txt, .userdata/r36s/): left alone
  printf '%s\n' "$hn" | grep -q -i -E '^(r3[0-9][a-z0-9]*|r35[a-z0-9]*|rg[0-9][a-z0-9]*|zyperos|rk[0-9]+|odroid[a-z0-9-]*|localhost|linux|buildroot|retro[a-z0-9-]*|anbernic[a-z0-9-]*)$' && hn=
  sed -e 's/^sys_wpa_supplicant=\([01]\)$/sys_WPASVC=\1/' \
      -e 's#input: .* as /devices/virtual/#input: Bluetooth device as /devices/virtual/#' \
      -e 's#\(BLUETOOTH HID [^[]*\)\[[^]]*\]#\1[device]#' |
  grep -v -i -E 'serial|ssid|passw|psk|wpa_|secret|token|credential|associat|authenticat|deauth|bssid|iccid|imei|paired|connected to|bluetoothctl|hcitool|device [0-9a-f]{2}:[0-9a-f]{2}' |
  awk '!(tolower($0) ~ /avrcp/ && $0 !~ /^Bluetooth device \(AVRCP\)$/)' |
  sed -e 's/^sys_WPASVC=/sys_wpa_supplicant=/' |   # only the service name (a 0 or 1): the filter above drops every other wpa_ line
  sed -e 's/\([0-9A-Fa-f]\{1,4\}:\)\{7\}[0-9A-Fa-f]\{1,4\}/ipv6/g' \
      -e 's/[0-9A-Fa-f]\{1,4\}\(:[0-9A-Fa-f]\{1,4\}\)*::[0-9A-Fa-f:]*/ipv6/g' \
      -e 's/::[0-9A-Fa-f]\{1,4\}\(:[0-9A-Fa-f]\{1,4\}\)*/ipv6/g' \
      -e 's/\([0-9A-Fa-f]\{2\}\)[:-]\([0-9A-Fa-f]\{2\}\)[:-]\([0-9A-Fa-f]\{2\}\)[:-][0-9A-Fa-f]\{2\}[:-][0-9A-Fa-f]\{2\}[:-][0-9A-Fa-f]\{2\}/\1:\2:\3:xx:xx:xx/g' \
      -e 's/[0-9]\{1,3\}\.[0-9]\{1,3\}\.[0-9]\{1,3\}\.[0-9]\{1,3\}/x.x.x.x/g' \
      -e 's#/home/[^/ ]*#/home/user#g' -e 's#/Users/[^/ ]*#/Users/user#g' |
  if [ -n "$hn" ] && [ ${#hn} -ge 2 ]; then sed -e "s/$(printf '%s' "$hn" | sed 's/[.[\*^$]/\\&/g')/host/g"; else cat; fi
}

body() {
  sec "Toolbox and ZyperOS"
  v=$(sed -n '1p' "$APP/version.txt" 2> /dev/null | tr -cd '0-9A-Za-z._-'); kv "Toolbox version" "${v:-0.1.0}"   # same file and default as About
  sv=$(sed -n 's/^version //p' "$ETC/zyperos/system" 2> /dev/null | head -1); kv "ZyperOS version" "${sv:-unknown}"
  su=$(sed -n 's/^update //p' "$ETC/zyperos/system" 2> /dev/null | head -1); [ -n "$su" ] && kv "ZyperOS update level" "$su"
  kv "Report made" "$(date '+%Y-%m-%d %H:%M' 2> /dev/null)"
  kv "Uptime" "$(awk '{s=int($1); printf "%dd %02dh %02dm", s/86400, (s%86400)/3600, (s%3600)/60}' "$PRC/uptime" 2> /dev/null)"

  sec "How Toolbox was installed"
  # only: the store's state file has the key "toolbox" at the top level (nothing else from it is read or written), store present, store version
  st=$USERDATA_PATH/.r36s-store.json; via="by hand (Ports)"
  if [ -f "$st" ]; then
    if command -v python3 > /dev/null 2>&1; then
      python3 -c 'import json,sys; sys.exit(0 if "toolbox" in json.load(open(sys.argv[1])) else 1)' "$st" 2> /dev/null && via="R36S Store"
    else grep -q '"toolbox"[[:space:]]*:' "$st" 2> /dev/null && via="R36S Store"; fi
  fi
  kv "Installed with" "$via"
  if [ -f "$PORTS/R36S Store.sh" ] || [ -d "$PORTS/r36s-store" ]; then kv "R36S Store present" "yes"; else kv "R36S Store present" "no"; fi
  sver=$(sed -n '1p' "$PORTS/r36s-store/store-version.txt" 2> /dev/null | tr -cd '0-9A-Za-z._-'); [ -n "$sver" ] && kv "Store version" "$sver"

  sec "Device"
  kv "Model" "$(rd "$PRC/device-tree/model")"
  kv "Compatible" "$(rd "$PRC/device-tree/compatible")"

  sec "Kernel"
  kv "Kernel" "$(uname -srvm 2> /dev/null)"
  c=$(tr ' ' '\n' < "$PRC/cmdline" 2> /dev/null | grep -E '^(zyperos|zy_|panel|board|console|video|quiet|rootwait)' | tr '\n' ' ')
  [ -n "$c" ] && kv "Boot options (filtered)" "$c"

  sec "CPU, memory and SD card"
  if [ -r "$PRC/cpuinfo" ]; then
    kv "CPU cores" "$(grep -c '^processor' "$PRC/cpuinfo")"
    grep -E '^(Hardware|model name|Processor|CPU implementer|CPU architecture|CPU part|BogoMIPS|Features)' "$PRC/cpuinfo" | sort -u | head -12
  fi
  kv "RAM" "$(sed -n 's/^MemTotal: *//p' "$PRC/meminfo" 2> /dev/null)"
  kv "SD card" "$(to df -h "$SD" | sed -n '2p' | awk '{print $2 " total, " $3 " used, " $4 " free"}')"

  sec "Screen"
  for f in "$SYS"/class/graphics/fb*; do [ -d "$f" ] || continue
    kv "$(basename "$f")" "$(rd "$f/name") $(rd "$f/virtual_size") $(rd "$f/bits_per_pixel")bpp"
  done
  for c in "$SYS"/class/drm/card*-*; do [ -d "$c" ] || continue
    kv "$(basename "$c")" "$(rd "$c/status") $(sed -n '1p' "$c/modes" 2> /dev/null)"
  done
  for b in "$SYS"/class/backlight/*; do [ -d "$b" ] && kv "Backlight" "$(basename "$b") max $(rd "$b/max_brightness")"; done

  sec "Boot files (r36s-boot.txt: zy_ lines and the chosen DTB/overlay only)"
  bd=; mounted=
  if [ -n "$TOOLBOX_BOOT" ] && [ -f "$TOOLBOX_BOOT/r36s-boot.txt" ]; then bd=$TOOLBOX_BOOT
  else
    bd=$(awk '{print $2}' "$PRC/mounts" 2> /dev/null | while read -r m; do [ -f "$m/r36s-boot.txt" ] && { echo "$m"; break; }; done)
    if [ -z "$bd" ] && [ "$(id -u 2> /dev/null)" = 0 ]; then   # ZyperOS does not mount it: read only, in a temporary folder
      for dv in /dev/mmcblk0p1 /dev/mmcblk1p1 /dev/mmcblk2p1; do
        [ -b "$dv" ] || continue; mkdir -p /tmp/toolbox-report-boot
        if to mount -t vfat -o ro "$dv" /tmp/toolbox-report-boot; then
          if [ -f /tmp/toolbox-report-boot/r36s-boot.txt ]; then bd=/tmp/toolbox-report-boot; mounted=1; break; else umount /tmp/toolbox-report-boot 2> /dev/null; fi
        fi
      done
    fi
  fi
  if [ -n "$bd" ]; then
    grep -E '^[[:space:]]*(zy_[A-Za-z0-9_]*|dtoverlay|overlay|dtb|fdt)[A-Za-z0-9_]*[[:space:]]*=' "$bd/r36s-boot.txt" 2> /dev/null | head -30
    [ -n "$mounted" ] && umount /tmp/toolbox-report-boot 2> /dev/null
  else echo "(r36s-boot.txt not found)"; fi

  sec "Input devices (names)"
  # a Bluetooth / virtual device carries the owner's name (e.g. headphones): never written, only "Bluetooth device (AVRCP)"
  awk '/^N: Name=/ {n=$0; sub(/^N: Name="/, "", n); sub(/"$/, "", n); next}
       /^S: Sysfs=/ {sf=$0}
       /^$/ {if (n != "") {if (sf ~ /\/devices\/virtual\// || n ~ /AVRCP|[Bb]luetooth/) print "Bluetooth device (AVRCP)"; else print n} n=""; sf=""}
       END {if (n != "") {if (sf ~ /\/devices\/virtual\// || n ~ /AVRCP|[Bb]luetooth/) print "Bluetooth device (AVRCP)"; else print n}}' "$PRC/bus/input/devices" 2> /dev/null

  sec "LEDs"
  ls "$SYS/class/leds" 2> /dev/null || echo "(none found)"

  sec "Sound cards"
  grep -E '^ *[0-9]+ \[' "$PRC/asound/cards" 2> /dev/null || echo "(none found)"

  sec "Battery and power sensors"
  for p in "$SYS"/class/power_supply/*; do [ -d "$p" ] || continue
    fl=; for f in voltage_now voltage_avg current_now current_avg capacity temp status online charge_now; do [ -e "$p/$f" ] && fl="$fl $f"; done
    kv "$(basename "$p")" "type=$(rd "$p/type") files:${fl:- none}"
  done

  sec "Wi-Fi and Bluetooth chips"
  if command -v lsusb > /dev/null 2>&1; then to lsusb | sed 's/^Bus [0-9]* Device [0-9]*: //'; fi
  for d in "$SYS"/bus/usb/devices/*; do [ -r "$d/idVendor" ] || continue
    drv=; for i in "$d":*; do [ -e "$i/driver" ] && drv="$drv $(basename "$(readlink "$i/driver" 2> /dev/null)")"; done
    kv "USB $(rd "$d/idVendor"):$(rd "$d/idProduct")" "$(rd "$d/manufacturer") $(rd "$d/product") driver:${drv:- none}"
  done
  for n in "$SYS"/class/net/*; do [ -d "$n" ] || continue
    kv "Network interface $(basename "$n")" "driver $(basename "$(readlink "$n/device/driver" 2> /dev/null)")"
  done
  [ -d "$SYS/class/bluetooth/hci0" ] && kv "Bluetooth hci0" "present" || kv "Bluetooth hci0" "not present"
  kv "Loaded modules" "$( (to lsmod || sed 's/ .*//' "$PRC/modules") 2> /dev/null | awk 'NR>1 || !/^Module/ {print $1}' | sort | tr '\n' ' ')"

  sec "Kernel messages (filtered, 150 lines at most)"
  dm=$(mktemp 2> /dev/null || echo "/tmp/toolbox-dmesg.$$")
  to dmesg | grep -i -E 'wifi|bluetooth|btusb|rtl|firmware|panel|dsi|mipi|drm|input|battery|rk817|i2c' | grep -v -i -E 'looking up .* supply|regulator' > "$dm"
  grep -i -E 'wifi|bluetooth|btusb|rtl|firmware|panel|drm|mipi|input' "$dm" | head -150 > "$dm.p"   # the useful ones first, up to the cap
  np=$(wc -l < "$dm.p" | tr -d ' '); cat "$dm.p"
  [ "$np" -lt 150 ] && grep -v -i -E 'wifi|bluetooth|btusb|rtl|firmware|panel|drm|mipi|input' "$dm" | head -$((150 - np))
  rm -f "$dm" "$dm.p"

  sec "Services"
  sh "$APP/services.sh" check 2> /dev/null || echo "(services.sh not available)"

  sec "Autostart"
  sh "$APP/startup.sh" check 2> /dev/null || echo "(startup.sh not available)"
}

make_text() {
  t=$(mktemp 2> /dev/null || echo "/tmp/toolbox-report.$$"); body | san > "$t"
  echo "This report has no passwords, Wi-Fi names, MAC/IP addresses or serial numbers."
  echo "Device report"
  cat "$t"
  printf '\n== Sections ==\n'; grep '^== ' "$t" | grep -v '^== Sections' | sed 's/^== \(.*\) ==$/- \1/'
  rm -f "$t"
}

case "$1" in
  print) make_text ;;
  make)
    mkdir -p "$OUT" 2> /dev/null || { echo "Cannot create the report folder"; exit 1; }
    name="Device report $(date '+%Y-%m-%d %H.%M').txt"
    tmp="$OUT/.report.tmp"
    make_text > "$tmp" 2> /dev/null && mv -f "$tmp" "$OUT/$name" || { rm -f "$tmp"; echo "Cannot write the report"; exit 1; }
    echo "report/$name"; exit 0 ;;
  *) echo "usage: report.sh make | print" >&2; exit 2 ;;
esac
