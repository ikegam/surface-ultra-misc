#!/bin/bash
# Remove the keyboard backlight service. The keyboard keeps working; the backlight key still cycles levels.
#   sudo ./uninstall-backlight.sh
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
systemctl disable --now surface-kbd-backlight 2>/dev/null
rm -f /etc/systemd/system/surface-kbd-backlight.service /usr/local/sbin/surface-kbd-backlight
systemctl daemon-reload
