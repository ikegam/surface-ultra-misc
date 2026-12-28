#!/bin/sh
# Install the battery-aware panel refresh switch (run with sudo).
set -e
here=$(cd "$(dirname "$0")" && pwd)
install -m755 "$here/surface-display-power" /usr/local/bin/
install -m755 "$here/surface-display-power-trigger" /usr/local/sbin/
install -Dm644 "$here/surface-display-power.service" /etc/systemd/user/surface-display-power.service
install -m644 "$here/63-surface-display-power.rules" /etc/udev/rules.d/
udevadm control --reload
systemctl --global enable surface-display-power.service
/usr/local/sbin/surface-display-power-trigger
echo "installed; also add the monitors.lua snippet from README.md so a config reload keeps the right rate"
