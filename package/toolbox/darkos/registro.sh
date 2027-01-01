#!/bin/sh
# Toolbox su dArkOSen: prende il posto di pulso36-registro-sd (battery-service.sh lo copia con quel nome). Il registro lo tiene systemd.
U=pulso36-registro.service
case "$1" in
  status) systemctl is-active --quiet "$U" ;;
  start) systemctl start "$U" > /dev/null 2>&1 ;;
  stop) systemctl stop "$U" > /dev/null 2>&1; exit 0 ;;
  *) exit 0 ;;
esac
