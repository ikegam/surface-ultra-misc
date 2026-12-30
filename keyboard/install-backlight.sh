#!/bin/bash
# Keyboard backlight as a LED (surface::kbd_backlight): levels, idle off, re-send after resume/lid open.
#   sudo ./install-backlight.sh
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
install -m755 "$here/surface-kbd-backlight" /usr/local/sbin/surface-kbd-backlight
install -m644 "$here/surface-kbd-backlight.service" /etc/systemd/system/surface-kbd-backlight.service
systemctl daemon-reload
systemctl enable surface-kbd-backlight
systemctl restart surface-kbd-backlight
sleep 2
journalctl -u surface-kbd-backlight -n 3 --no-pager -o cat
