#!/bin/bash
# Install n1x-wake-timer with DKMS, load it at every boot and install the sleep hook.
#   sudo ./install.sh          # wake every 7200 s (2 h) and go back to sleep
#   sudo ./install.sh 3600     # another period in seconds; 0 = load the module but never wake by itself
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
period=${1:-7200}
[[ $period =~ ^[0-9]+$ ]] || { echo "period must be a number of seconds"; exit 1; }
PKG=n1x-wake-timer VER=1.0 SRC=/usr/src/n1x-wake-timer-1.0
dkms status "$PKG/$VER" | grep -q . && dkms remove "$PKG/$VER" --all
rm -rf "$SRC"; install -d "$SRC"
install -m644 "$here"/{Makefile,Kbuild,dkms.conf,n1x_wake_timer.c} "$SRC/"
dkms install "$PKG/$VER"
echo "options n1x_wake_timer period=$period" > /etc/modprobe.d/n1x-wake-timer.conf
echo "n1x_wake_timer" > /etc/modules-load.d/n1x-wake-timer.conf
install -Dm755 "$here/n1x-wake-timer.sleep" /usr/lib/systemd/system-sleep/n1x-wake-timer
rmmod n1x_wake_timer 2>/dev/null || true
modprobe n1x_wake_timer
journalctl -k -b --no-pager | grep n1x_wake_timer | tail -3
[ -r /sys/module/n1x_wake_timer/parameters/period ] || { echo "!! module did not load; see journalctl -k"; exit 1; }
echo "OK: loaded, period=$(cat /sys/module/n1x_wake_timer/parameters/period) s. Test it with: sudo $here/wake-test.sh"
