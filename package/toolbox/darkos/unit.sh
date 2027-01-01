# Toolbox su dArkOSen: i servizi li tiene systemd (niente boot.d). Si include dopo aver messo APP, D, CTL, PID, USERDATA_PATH e UNIT.
# Prove: TH_UNITDIR e un systemctl finto nel PATH.
UNITF=${TH_UNITDIR:-/etc/systemd/system}/$UNIT
unit_write() {   # $1 = descrizione. PATH: prima il wpa_cli che parla con NetworkManager
  cat > "$UNITF.new" <<EOF2 && mv "$UNITF.new" "$UNITF" && systemctl daemon-reload && systemctl enable --no-reload "$UNIT"
[Unit]
Description=$1
RequiresMountsFor="$D"
After=NetworkManager.service

[Service]
Environment="USERDATA_PATH=$USERDATA_PATH" TOOLBOX_OS=darkos "PATH=$APP/darkos:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"
ExecStart=/bin/sh "$CTL" run
Restart=on-failure
RestartSec=30

[Install]
WantedBy=multi-user.target
EOF2
}
unit_start() {
  systemctl start "$UNIT" > /dev/null 2>&1 || return 1
  for i in 1 2 3; do running && return 0; sleep 1; done
  return 1
}
unit_stop() { [ -f "$UNITF" ] && systemctl stop "$UNIT" > /dev/null 2>&1; return 0; }
unit_remove() { [ -f "$UNITF" ] || return 0; systemctl disable "$UNIT" > /dev/null 2>&1; rm -f "$UNITF"; systemctl daemon-reload > /dev/null 2>&1; }
