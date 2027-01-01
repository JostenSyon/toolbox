#!/bin/sh
# Toolbox, pagina Battery: instala / quita el registro de bateria, que es el MISMO servicio de Pulso 36 (una sola copia en la consola).
#   battery-service.sh install | remove | status
# Las copias de battery/ son identicas a las del fork de Pulso 36 (sistema/); se instalan solo si no hay ninguna o son mas nuevas
# (VERSION=), nunca se baja de version. Quien lo apaga lo apaga del todo (tambien para Pulso 36); el CSV nunca se borra.
# El arranque con la consola es el gancho comun de boot.d (boot-hook.sh add: una linea en launch.sh, siempre quirurgica).
# Pruebas: USERDATA_PATH, PULSO_UD, PULSO_PORTS, ZYPEROS_LAUNCH, BATSRC (carpeta con las copias).
APP=$(cd "$(dirname "$0")" && pwd)
SRC=${BATSRC:-$APP/battery}
if [ -z "$USERDATA_PATH" ]; then
  USERDATA_PATH=/mnt/SDCARD/.userdata/r36s
  for d in /mnt/SDCARD/.userdata/*/; do [ -f "${d}boot.env" ] && { USERDATA_PATH=${d%/}; break; }; done
fi
export USERDATA_PATH
UD=${PULSO_UD:-$USERDATA_PATH/pulso36}
CTL=$UD/pulso36-registro-sd
HOOK=$USERDATA_PATH/boot-hook.sh
ver() { sed -n 's/^VERSION=\([0-9]*\).*/\1/p' "$1" 2> /dev/null | head -1; }
# las copias de aqui se instalan si no hay ninguna o son mas nuevas (cp + mv atomicos); un script viejo sin VERSION cuenta como 0.
# Pone changed=1 si cambio uno que ya estaba (el que corre es de la copia vieja).
deploy() {
  mkdir -p "$UD" || return 1; changed=0
  for f in pulso36-registro pulso36-registro-sd; do
    vn=$(ver "$SRC/$f"); vo=$(ver "$UD/$f")
    if [ ! -f "$UD/$f" ] || [ "${vn:-0}" -gt "${vo:-0}" ]; then
      [ -f "$UD/$f" ] && changed=1
      cp "$SRC/$f" "$UD/$f.new" && chmod 755 "$UD/$f.new" && mv "$UD/$f.new" "$UD/$f" || { rm -f "$UD/$f.new"; return 1; }
    fi
  done
  return 0
}
# dArkOSen: lo stesso registro, tenuto da systemd col nome di Pulso 36 (pulso36-registro.service: una sola copia in console).
# Al posto di pulso36-registro-sd va darkos/registro.sh, cosi' battery.sh e services.sh non cambiano.
UNITF=${TH_UNITDIR:-/etc/systemd/system}/pulso36-registro.service
darkos_install() {
  [ -f "$SRC/pulso36-registro" ] && [ -f "$APP/darkos/registro.sh" ] || { echo "the log files are missing"; exit 3; }
  mkdir -p "$UD" && cp "$SRC/pulso36-registro" "$UD/pulso36-registro" && cp "$APP/darkos/registro.sh" "$CTL" || { echo "could not copy the log files"; exit 1; }
  dir=
  [ -f "$UNITF" ] && dir=$(sed -n 's/^DIR=//p' "${TB_ETC:-/etc}/default/pulso36-registro" 2> /dev/null | tail -1)   # messo da Pulso 36: la sua cartella
  [ -n "$dir" ] || dir=$(sed -n 's/^DIR=//p' "$UD/registro.conf" 2> /dev/null | tail -1)
  if [ -z "$dir" ]; then
    PP=${PULSO_PORTS:-/roms/ports}/pulso36
    if [ -d "$PP" ]; then dir=$PP/conf/registro; else dir=$UD/registro; fi
  fi
  mkdir -p "$dir" && printf 'DIR=%s\n' "$dir" > "$UD/registro.conf" || { echo "could not write the settings"; exit 1; }
  : > "$UD/registro.on"
  if [ ! -f "$UNITF" ]; then
    cat > "$UNITF.new" <<EOF2 && mv "$UNITF.new" "$UNITF" || { echo "could not write the service"; exit 1; }
[Unit]
Description=Toolbox battery log
RequiresMountsFor="$UD"

[Service]
Environment="PULSO_REGISTRO_CONF=$UD/registro.conf"
ExecStart=/bin/bash "$UD/pulso36-registro"
Restart=on-failure
RestartSec=30

[Install]
WantedBy=multi-user.target
EOF2
  fi
  systemctl daemon-reload > /dev/null 2>&1
  boot=ok; systemctl enable pulso36-registro.service > /dev/null 2>&1 || boot=no
  systemctl restart pulso36-registro.service > /dev/null 2>&1 || { echo "the log did not start"; exit 1; }
  echo "installed boot=$boot"
}
darkos_remove() {
  systemctl disable --now pulso36-registro.service > /dev/null 2>&1
  rm -f "$UNITF"; systemctl daemon-reload > /dev/null 2>&1
  rm -f "$UD/registro.conf" "$UD/registro.on" "$UD/pulso36-registro" "$CTL"
  [ -f "$CTL" ] || [ -f "$UNITF" ] && { echo "could not remove the log files"; exit 1; }
  echo "removed"
}
if [ "$TOOLBOX_OS" = darkos ]; then
  case "$1" in
    install) darkos_install; exit 0 ;;
    remove) darkos_remove; exit 0 ;;
  esac
fi
case "$1" in
  status)
    [ -f "$CTL" ] && [ -f "$UD/registro.conf" ] && echo "installed=yes" || echo "installed=no"
    [ -f "$CTL" ] && echo "version=$(ver "$CTL")"; exit 0 ;;
  install)
    [ -f "$SRC/pulso36-registro-sd" ] && [ -f "$SRC/pulso36-registro" ] || { echo "the log files are missing"; exit 3; }
    deploy || { echo "could not copy the log files"; exit 1; }
    [ "$changed" = 1 ] && sh "$CTL" stop   # el que corre es de la copia vieja: se vuelve a arrancar abajo
    if [ ! -f "$UD/registro.conf" ]; then   # sin conf (nuevo, o tras un remove): la MISMA carpeta que usa Pulso 36, para no partir el CSV
      PP=${PULSO_PORTS:-/mnt/SDCARD/Roms/Ports}/pulso36
      aj=$(sed -n 's/^registro=//p' "$PP/conf/ajustes.txt" 2> /dev/null | tail -1); aj=${aj%/}   # ajustes.txt de Pulso (clave registro)
      dir=
      for c in "$aj" "$PP/conf/registro" /roms/ports/pulso36/conf/registro "$UD/registro"; do   # la primera con un CSV ya escrito
        [ -n "$c" ] && ls "$c"/registro-*.csv > /dev/null 2>&1 && { dir=$c; break; }
      done
      if [ -z "$dir" ]; then   # ninguna tiene CSV: la regla de Pulso (ajustes.txt, si no conf/registro de su carpeta); sin Pulso, la nuestra
        if [ -n "$aj" ]; then dir=$aj; elif [ -d "$PP" ]; then dir=$PP/conf/registro; else dir=$UD/registro; fi
      fi
      mkdir -p "$dir" && printf 'DIR=%s\n' "$dir" > "$UD/registro.conf" || { echo "could not write the settings"; exit 1; }
    fi
    : > "$UD/registro.on"
    # arranque con la consola: boot.d/pulso36.sh (el mismo que pone Pulso 36) y, si falta, la linea comun en launch.sh
    boot=ok
    if [ ! -f "$USERDATA_PATH/boot.d/pulso36.sh" ] || ! sh "$HOOK" status 2> /dev/null | grep -qx hook=yes; then
      [ -f "$HOOK" ] || { cp "$SRC/boot-hook.sh" "$HOOK.new" && chmod 755 "$HOOK.new" && mv "$HOOK.new" "$HOOK"; }
      { printf '#!/bin/sh\n# Pulso 36: registro de bateria\n'; printf 'D=${USERDATA_PATH:-%s}\n' "$USERDATA_PATH"; printf '[ -f "$D/pulso36/pulso36-registro-sd" ] && sh "$D/pulso36/pulso36-registro-sd" boot\n'; } > "$UD/boot-d.sh"
      sh "$HOOK" add pulso36 "$UD/boot-d.sh" > /dev/null 2>&1 || boot=no; rm -f "$UD/boot-d.sh"
    fi
    sh "$CTL" start || { echo "the log did not start"; exit 1; }
    echo "installed boot=$boot"; exit 0 ;;
  remove)
    # quitar del todo, sin depender de la version del script instalado (uno viejo no conoce "uninstall"): parar, gancho, archivos; el CSV no se toca
    [ -f "$CTL" ] && sh "$CTL" stop
    [ -f "$HOOK" ] && sh "$HOOK" remove pulso36 > /dev/null 2>&1
    rm -f "$UD/registro.conf" "$UD/registro.on" "$UD/pulso36-registro" "$CTL" "$UD/registro.users"/* 2> /dev/null; rmdir "$UD/registro.users" 2> /dev/null
    [ -f "$CTL" ] || [ -f "$UD/registro.conf" ] && { echo "could not remove the log files"; exit 1; }
    echo "removed"; exit 0 ;;
  *) echo "usage: battery-service.sh install | remove | status" >&2; exit 2 ;;
esac
