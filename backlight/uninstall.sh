#!/bin/bash
# Remove the automatic brightness service.
#   sudo ./uninstall.sh
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
systemctl disable --now n1x-auto-brightness.service 2>/dev/null
rm -f /etc/systemd/system/n1x-auto-brightness.service /usr/local/sbin/n1x-auto-brightness /usr/lib/systemd/system-sleep/n1x-auto-brightness
systemctl daemon-reload
echo "removed (the saved offset stays in /var/lib/n1x-auto-brightness)"
