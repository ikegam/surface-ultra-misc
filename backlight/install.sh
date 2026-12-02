#!/bin/bash
# Install the automatic brightness service (n1x-auto-brightness) and start it. It replaces the
# older n1x-edp-backlight daemon, which fights the NVIDIA driver's own backlight: that one is
# stopped and disabled if present.
#   sudo ./install.sh
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
[ -e /sys/class/backlight/nvidia_0/brightness ] || { echo "no /sys/class/backlight/nvidia_0: the NVIDIA driver's backlight is needed"; exit 1; }
systemctl disable --now n1x-edp-backlight.service 2>/dev/null || true
install -m755 "$here/n1x-auto-brightness" /usr/local/sbin/n1x-auto-brightness
install -m644 "$here/n1x-auto-brightness.service" /etc/systemd/system/n1x-auto-brightness.service
install -m755 "$here/n1x-auto-brightness.sleep" /usr/lib/systemd/system-sleep/n1x-auto-brightness
systemctl daemon-reload
systemctl enable n1x-auto-brightness.service
systemctl restart n1x-auto-brightness.service
sleep 3
systemctl --no-pager --lines=3 status n1x-auto-brightness.service | tail -4
