#!/bin/sh
# ZyperOS, Unlock frequencies. Nessun file di ZyperOS viene modificato: si copia un overlay sulla partizione di avvio e si
# cambia la riga zy_light= di r36s-boot.txt (l'overlay porta anche il colore del LED). Copia del file: r36s-boot.txt.pre-oc.
#   oc.sh status | set <ram 0|666|786> <cpu 0|1375> | restore
# La GPU a 600 MHz non c'e': provata, la console si e' bloccata (1,15 V, il massimo di vdd_logic).
D=$(cd "$(dirname "$0")" && pwd)
DT=${TOOLBOX_DT:-/proc/device-tree}
own=0; BM=${TOOLBOX_BOOT:-}

die() { echo "$*"; exit 1; }
cleanup() { sync; if [ "$own" = 1 ]; then umount "$BM"; elif [ "$own" = 2 ]; then mount -o remount,ro "$BM"; fi; }

boot_open() {   # boot_open ro|rw; la Toolbox puo' tenerla gia' montata, o montarla un attimo: si riprova
    [ -n "$BM" ] && return 0
    i=0
    while [ $i -lt 20 ]; do
        m=$(awk '$1=="/dev/mmcblk0p1"{print $2; exit}' /proc/mounts)
        if [ -n "$m" ]; then
            if [ "$1" = ro ]; then BM=$m; return 0; fi
            if mount -o remount,rw "$m" 2>/dev/null; then BM=$m; own=2; return 0; fi
        else
            mkdir -p /tmp/toolbox-oc
            if mount -t vfat -o "$1" /dev/mmcblk0p1 /tmp/toolbox-oc 2>/dev/null; then BM=/tmp/toolbox-oc; own=1; return 0; fi
        fi
        i=$((i+1)); sleep 1
    done
    return 1
}

# gli overlay puntano a questi nomi: se uno manca (altra console, altro ZyperOS), l'avvio fallirebbe
supported() {
    for s in red_green_led vdd_arm cpu0_opp_table r36s_dmc_opp_table; do [ -e "$DT/__symbols__/$s" ] || return 1; done
    [ -f "$BM/r36s-boot.txt" ] || return 1
    grep -qE '^(zy_clone|zy_dtb|zy_overlay)=.' "$BM/r36s-boot.txt" && return 1
    return 0
}

current() { sed -n 's/^zy_light=//p' "$BM/r36s-boot.txt" | tr -d '\r' | tail -1; }
part() { echo "$1" | tr '-' '\n' | sed -n "s/^$2\([0-9]*\)\$/\1/p" | head -1; }
color_of() { case "$1" in green*) echo green ;; blue*) echo blue ;; *) echo "" ;; esac; }

write_light() {   # write_light <valore>  ("" = nessuna riga zy_light)
    f=$BM/r36s-boot.txt
    [ -e "$f.pre-oc" ] || cp "$f" "$f.pre-oc" || die "cannot copy the boot file"
    # la riga resta al suo posto; se non c'era, va in fondo
    awk -v v="$1" '/^zy_light=/ { if (v != "" && !d) { print "zy_light=" v; d = 1 } next } { print } END { if (v != "" && !d) print "zy_light=" v }' "$f" > "$f.new" || die "cannot write the boot file"
    a=$(grep -vc '^zy_light=' "$f"); b=$(grep -vc '^zy_light=' "$f.new")
    [ "$a" = "$b" ] || { rm -f "$f.new"; die "the boot file would change: nothing written"; }
    mv "$f.new" "$f" && sync
    [ "$(current)" = "$1" ] || die "the boot file was not written"
}

battery_ok() {
    for p in /sys/class/power_supply/*; do
        [ -r "$p/capacity" ] || continue
        case $(cat "$p/status" 2>/dev/null) in Charging|Full) return 0 ;; esac
        [ "$(cat "$p/capacity")" -ge 30 ] && return 0 || return 1
    done
    return 0
}

case "$1" in
status)
    boot_open ro || die "zyoc=busy"
    trap cleanup EXIT
    if supported; then echo zyoc=ok; else echo zyoc=no; fi
    v=$(current)
    r=$(part "$v" ram); c=$(part "$v" cpu)
    echo "zyram=${r:-0}"; echo "zycpu=${c:-0}"
    [ -f "$BM/r36s-boot.txt.pre-oc" ] && echo zybak=1
    ;;
set|restore)
    boot_open rw || die "boot partition busy"
    trap cleanup EXIT
    supported || die "this console is not supported"
    battery_ok || die "charge the battery to 30% first"
    col=$(color_of "$(current)")
    if [ "$1" = restore ]; then r=0; c=0; else r=${2:-0}; c=${3:-0}; fi
    case $r in 0|666|786) ;; *) die "bad RAM value" ;; esac
    case $c in 0|1375) ;; *) die "bad CPU value" ;; esac
    if [ "$r$c" = 00 ]; then write_light "$col"; echo ok; exit 0; fi
    name=${col:-oc}
    [ "$r" != 0 ] && name=$name-ram$r
    [ "$c" != 0 ] && name=$name-cpu$c
    src=$D/oc/light-$name.dtbo
    [ -s "$src" ] || die "missing file light-$name.dtbo"
    mkdir -p "$BM/overlays"
    cp "$src" "$BM/overlays/light-$name.dtbo.new" && cmp -s "$src" "$BM/overlays/light-$name.dtbo.new" && mv "$BM/overlays/light-$name.dtbo.new" "$BM/overlays/light-$name.dtbo" || die "cannot copy the overlay"
    write_light "$name"
    echo ok
    ;;
*) echo "usage: oc.sh status|set ram cpu|restore" >&2; exit 2 ;;
esac
