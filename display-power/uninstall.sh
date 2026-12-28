#!/bin/sh
# Remove the battery-aware panel refresh switch (run with sudo).
systemctl --global disable surface-display-power.service 2>/dev/null
rm -f /usr/local/bin/surface-display-power /usr/local/sbin/surface-display-power-trigger \
	/etc/systemd/user/surface-display-power.service /etc/udev/rules.d/63-surface-display-power.rules
udevadm control --reload
echo "removed; take the snippet out of ~/.config/hypr/monitors.lua and set the rate in the monitor panel again"
