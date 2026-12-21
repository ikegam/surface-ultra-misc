#!/bin/bash
# Back to the ACPI frame (48x2). The patched module stays; without the option it behaves as before.
set -u
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
rm -f /etc/modprobe.d/n1x-sdw-frame.conf
[ -x /usr/local/sbin/n1x-sdw-reload ] && /usr/local/sbin/n1x-sdw-reload 0
rm -f /usr/local/sbin/n1x-sdw-reload
