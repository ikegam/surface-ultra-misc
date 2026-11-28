#!/bin/bash
# Remove n1x-wake-timer.
#   sudo ./uninstall.sh
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
rm -f /etc/modprobe.d/n1x-wake-timer.conf /etc/modules-load.d/n1x-wake-timer.conf
rm -f /usr/lib/systemd/system-sleep/n1x-wake-timer
rmmod n1x_wake_timer 2>/dev/null
dkms remove n1x-wake-timer/1.0 --all
rm -rf /usr/src/n1x-wake-timer-1.0
echo "removed"
