#!/bin/sh
# Hook de arranque común para ZyperOS (sin systemd, sin sitio de escritura en la raíz): UNA línea en launch.sh que
# ejecuta, en segundo plano y con límite de tiempo, cada $USERDATA_PATH/boot.d/*.sh. Lo comparten Pulso 36 y quien
# quiera (si ya está la línea, solo se añade el propio script). Nunca restaura launch.sh desde una copia: añade o
# quita SOLO su línea (y antes de escribir guarda una copia de launch.sh en backup-launch/, que nunca se borra ni se usa sola), comprueba que sea exactamente la esperada y que lo único que cambia en el archivo sea esa línea.
#   boot-hook.sh status | add <nombre> <script> | remove <nombre> | ensure
# ensure = volver a poner la línea si falta (una actualización de ZyperOS reescribe launch.sh) y hay scripts en boot.d.
# Si algo no cuadra, no cambia nada, lo dice y sale con 2.
LAUNCH=${ZYPEROS_LAUNCH:-/mnt/SDCARD/ZyperOS/launch.sh}
if [ -z "$USERDATA_PATH" ]; then   # cada consola tiene su carpeta (device.sh la exporta); sin variable, la que tenga boot.env
  USERDATA_PATH=/mnt/SDCARD/.userdata/r36s
  for d in /mnt/SDCARD/.userdata/*/; do [ -f "${d}boot.env" ] && { USERDATA_PATH=${d%/}; break; }; done
fi
BD=$USERDATA_PATH/boot.d
BK=$USERDATA_PATH/backup-launch   # la misma carpeta y los mismos nombres que la Toolbox (patch_launcher.py, safety_copy)
MARK='# zyperos boot.d'
LINE='[ -d "$USERDATA_PATH/boot.d" ] && for f in "$USERDATA_PATH"/boot.d/*.sh; do [ -f "$f" ] && { timeout 10 sh "$f" > /dev/null 2>&1 & }; done || :   # zyperos boot.d'
ANCLA=device_card
T=$LAUNCH.bdnew
fallo() { echo "boot-hook: $1 (launch.sh no se toca)" >&2; rm -f "$T"; exit 2; }
# cuántas líneas llevan el marcador, y cuántas son EXACTAMENTE la nuestra
cuenta() { grep -cF -- "$MARK" "$LAUNCH"; }
exactas() { grep -cxF -- "$LINE" "$LAUNCH"; }
hay_scripts() { n=0; for f in "$BD"/*.sh; do [ -f "$f" ] && n=$((n + 1)); done; [ "$n" -gt 0 ]; }

# copia de seguridad ANTES de cada escritura: launch.sh.orig-first (la primera vez, como estaba al origen) y
# launch.sh.<fecha>-<hash12> si el contenido es nuevo; se guardan las últimas 5. Nunca se restaura sola.
copia() {
  mkdir -p "$BK" || return 1
  [ -e "$BK/launch.sh.orig-first" ] || cp -p "$LAUNCH" "$BK/launch.sh.orig-first" || return 1
  h=$(sha256sum "$LAUNCH" | cut -c1-12)
  set -- "$BK"/launch.sh.*-"$h"
  [ -e "$1" ] || cp -p "$LAUNCH" "$BK/launch.sh.$(date +%Y%m%d-%H%M%S)-$h" || return 1
  n=0; for f in $(ls -r "$BK"/launch.sh.2* 2> /dev/null); do n=$((n + 1)); [ "$n" -gt 5 ] && rm -f "$f"; done
  return 0
}

# $1 = poner | quitar: archivo nuevo, sh -n, y solo diferencia esa línea; después rename
cambiar() {
  [ -f "$LAUNCH" ] || fallo "no existe $LAUNCH"
  m=$(cuenta); e=$(exactas)
  if [ "$1" = poner ]; then
    [ "$m" = 0 ] || fallo "ya hay $m línea(s) con el marcador"
    [ "$(grep -cx "$ANCLA" "$LAUNCH")" = 1 ] || fallo "no reconozco launch.sh (la línea $ANCLA no es única)"
    awk -v L="$LINE" -v A="$ANCLA" '{ print } $0 == A { print L }' "$LAUNCH" > "$T" || fallo "no pude escribir el archivo nuevo"
  else
    [ "$m" = 1 ] && [ "$e" = 1 ] || fallo "las líneas con el marcador no son exactamente la esperada ($m con marcador, $e exactas)"
    grep -vxF -- "$LINE" "$LAUNCH" > "$T"
    [ "$?" -le 1 ] || fallo "no pude escribir el archivo nuevo"
  fi
  sh -n "$T" 2> /dev/null || fallo "el archivo nuevo no pasa sh -n"
  # solo cambia esa línea (sin depender del formato de diff, que varía): mismas líneas menos la nuestra, y tamaño distinto en exactamente su largo + salto
  tam=$(( ${#LINE} + 1 ))
  a=$(wc -c < "$LAUNCH"); n=$(wc -c < "$T")
  if [ "$1" = poner ]; then
    [ $((n - a)) = "$tam" ] || fallo "el tamaño no cuadra con una sola línea añadida"
    grep -vxF -- "$LINE" "$T" | cmp -s - "$LAUNCH" || fallo "la diferencia no es solo la línea nueva"
  else
    [ $((a - n)) = "$tam" ] || fallo "el tamaño no cuadra con una sola línea quitada"
    [ $(grep -cvxF -- "$LINE" "$LAUNCH") = $(( $(wc -l < "$T") )) ] || fallo "la diferencia no es solo la línea quitada"
  fi
  chmod --reference="$LAUNCH" "$T" 2> /dev/null || chmod "$(stat -c %a "$LAUNCH" 2> /dev/null || echo 755)" "$T"
  copia || fallo "no pude guardar la copia de seguridad"
  mv "$T" "$LAUNCH" || fallo "no pude cambiar el archivo"
  echo "hook: $1"
}

case "$1" in
  status)
    m=$(cuenta 2> /dev/null); [ "$m" = 1 ] && [ "$(exactas)" = 1 ] && echo "hook=yes" || echo "hook=no"
    for f in "$BD"/*.sh; do [ -f "$f" ] && echo "script=$(basename "$f" .sh)"; done; exit 0 ;;
  add)
    [ -n "$2" ] && [ -f "$3" ] || { echo "uso: boot-hook.sh add <nombre> <script>" >&2; exit 2; }
    case "$2" in *[!A-Za-z0-9_-]*) echo "nombre no válido" >&2; exit 2 ;; esac
    mkdir -p "$BD" && cp "$3" "$BD/$2.sh.new" && chmod 755 "$BD/$2.sh.new" && mv "$BD/$2.sh.new" "$BD/$2.sh" || exit 1
    if [ "$(cuenta)" = 0 ]; then cambiar poner || { rm -f "$BD/$2.sh"; exit 2; }
    elif [ "$(exactas)" != 1 ]; then rm -f "$BD/$2.sh"; fallo "hay una línea con el marcador que no es la esperada"; fi
    echo "script $2 en boot.d" ;;
  remove)
    [ -n "$2" ] || exit 2
    rm -f "$BD/$2.sh"
    if ! hay_scripts && [ "$(cuenta)" != 0 ]; then   # nadie más lo usa: se quita la línea
      cambiar quitar || exit 2
      rmdir "$BD" 2> /dev/null   # las copias de backup-launch/ y los .orig/.btorig no se tocan
    fi
    echo "script $2 quitado" ;;
  ensure)
    hay_scripts || exit 0
    [ "$(cuenta)" = 0 ] && cambiar poner
    exit 0 ;;
  *) echo "uso: boot-hook.sh status | add <nombre> <script> | remove <nombre> | ensure" >&2; exit 2 ;;
esac
