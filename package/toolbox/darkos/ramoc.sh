#!/bin/sh
# Toolbox su dArkOSen, Overclock: aggiunge / toglie il gradino RAM 928 MHz nel device tree della partizione di avvio.
#   ramoc.sh status|add|remove|restore     status -> state=stock|added|no, bak=1|0
# Non alza nessun limite (lo fa turbo.sh) e non riavvia. La prima volta tiene una copia .dtb.bak, che non si sovrascrive mai.
# Provato su una sola console (RK3326, R36S). Prove senza toccare niente: OC_BOOT, OC_SYS = cartelle finte.
B=${OC_BOOT:-/boot}
SYS=${OC_SYS:-/sys}
T=/dmc-opp-table
N=$T/opp-928000000
UV=1100000
die() { echo "$1"; exit "${2:-1}"; }
command -v fdtget > /dev/null 2>&1 && command -v fdtput > /dev/null 2>&1 || { [ "$1" = status ] && { echo state=no; exit 0; }; die "fdtput is missing"; }
# il file che si avvia davvero: quello che boot.ini carica
name=$(sed -n 's/^load mmc [0-9:]* \${dtb_loadaddr} \([A-Za-z0-9._-]*\.dtb\).*/\1/p' "$B/boot.ini" 2> /dev/null | sort -u)
[ "$(printf '%s\n' "$name" | grep -c .)" = 1 ] || name=   # piu' file diversi: non si sa quale si avvia, non si tocca
F=$B/$name
state() {
  [ -n "$name" ] && [ -f "$F" ] && fdtget -t u "$F" $T/opp-786000000 opp-hz > /dev/null 2>&1 || { echo no; return; }
  if fdtget -t u "$F" $N opp-hz > /dev/null 2>&1; then echo added; else echo stock; fi
}
[ "$1" = status ] && { echo "state=$(state)"; if [ -n "$name" ] && [ -f "$F.bak" ]; then echo bak=1; else echo bak=0; fi; exit 0; }
case "$1" in add|remove|restore) ;; *) die "usage: ramoc.sh status|add|remove|restore" 2 ;; esac

s=$(state); [ "$s" = no ] && die "this console is not supported"
[ "$1" = add ] && [ "$s" = added ] && die "928 MHz is already there"
[ "$1" = remove ] && [ "$s" = stock ] && die "928 MHz is not there"
# con la batteria quasi scarica non si scrive sulla partizione di avvio
c=$(cat "$SYS/class/power_supply/battery/capacity" 2> /dev/null); p=$(cat "$SYS/class/power_supply/battery/status" 2> /dev/null)
[ "${c:-0}" -ge 30 ] 2> /dev/null || [ "$p" = Charging ] || [ "$p" = Full ] || die "battery too low"

W=$(mktemp -d) || die "no temporary folder"
trap 'rm -f "$W/new.dtb" "$W/n.dtb" "$W/a.dts" "$W/b.dts"; rmdir "$W" 2> /dev/null; rm -f "$F.new" "$F.bak.new"' EXIT
cp "$F" "$W/new.dtb" || die "could not read the board file"
if [ "$1" = add ]; then
  max=$(fdtget -t u "$F" $T rockchip,max-volt 2> /dev/null); [ "${max:-0}" -ge "$UV" ] 2> /dev/null || die "voltage limit too low"
  fdtput -c "$W/new.dtb" $N && fdtput -t u "$W/new.dtb" $N opp-hz 0 928000000 || die "could not change the copy"
  # le stesse proprieta' di voltaggio che ha il gradino 786 (cambiano da una versione del chip all'altra)
  for q in $(fdtget -p "$F" $T/opp-786000000 | grep '^opp-microvolt'); do
    # stesso numero di valori del gradino 786; mai meno volt di lui, mai piu' del massimo della scheda
    new=; for old in $(fdtget -t u "$F" $T/opp-786000000 "$q"); do v=$UV; [ "$old" -gt "$v" ] && v=$old; [ "$v" -gt "$max" ] && v=$max; new="$new $v"; done
    [ -n "$new" ] && fdtput -t u "$W/new.dtb" $N "$q" $new || die "could not change the copy"
  done
  fdtget -t u "$W/new.dtb" $N opp-microvolt > /dev/null 2>&1 || die "the copy is not right"
elif [ "$1" = restore ]; then
  # si rimette la copia solo se rispetto al file di adesso cambia soltanto il nostro gradino: dopo un aggiornamento del
  # sistema la copia sarebbe vecchia
  [ -f "$F.bak" ] || die "no copy of the board file"
  command -v dtc > /dev/null 2>&1 || die "dtc is missing"
  i=a; for x in "$F" "$F.bak"; do cp "$x" "$W/n.dtb" || die "could not read the board file"; fdtput -r "$W/n.dtb" $N 2> /dev/null; dtc -q -s -I dtb -O dts -o "$W/$i.dts" "$W/n.dtb" || die "could not compare the files"; i=b; done
  cmp -s "$W/a.dts" "$W/b.dts" || die "the system changed the file since the copy"
  cp "$F.bak" "$W/new.dtb" || die "could not read the copy"
else
  fdtput -r "$W/new.dtb" $N || die "could not change the copy"
  ! fdtget -t u "$W/new.dtb" $N opp-hz > /dev/null 2>&1 || die "the copy is not right"
fi
fdtget -t u "$W/new.dtb" $T/opp-786000000 opp-hz > /dev/null 2>&1 || die "the copy is not right"

if [ ! -f "$F.bak" ]; then
  cp "$F" "$F.bak.new" && sync && cmp -s "$F" "$F.bak.new" && mv "$F.bak.new" "$F.bak" && sync || die "could not make the backup"
  printf 'If the console does not start: on a computer, open this partition and copy\n%s.bak over %s\n' "$name" "$name" > "$B/TOOLBOX-RESTORE.txt"
fi
fdtget -t u "$F.bak" $T/opp-786000000 opp-hz > /dev/null 2>&1 || die "the backup on the card is damaged"
cp "$W/new.dtb" "$F.new" && sync && cmp -s "$W/new.dtb" "$F.new" || die "could not write (boot partition full?)"
mv "$F.new" "$F" && sync && cmp -s "$W/new.dtb" "$F" || { cp "$F.bak" "$F"; sync; die "could not replace the board file, the copy is back"; }
echo "done"
