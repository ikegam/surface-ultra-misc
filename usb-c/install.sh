#!/bin/bash
# USB-C port info (UCSI over the EC's SAM HID mailbox) for the Surface Laptop Ultra.
# Needs ssam-helper with the USB-C node (ssam-helper/install.sh, 2027-01-01 or later).
# usage: sudo ./install.sh
set -euo pipefail
PKG=n1x-surface-ucsi
VER=1.0
KVER=$(uname -r)
HERE=$(dirname "$(readlink -f "$0")")
SRC=/usr/src/$PKG-$VER
[ "$(id -u)" = 0 ] || { echo "run as root: sudo $0" >&2; exit 1; }

echo "== source -> $SRC"
rm -rf "$SRC"; install -d "$SRC"
install -m644 "$HERE"/{Kbuild,dkms.conf,surface_ucsi.c,ucsi.h} "$SRC"/
echo "== dkms install $PKG/$VER ($KVER)"
dkms status "$PKG/$VER" | grep -q . && dkms remove "$PKG/$VER" --all
dkms install "$PKG/$VER" -k "$KVER"
echo "== load"
modprobe surface_hid || true
modprobe surface_ucsi
sleep 3
ls /sys/class/typec/ 2>/dev/null || echo "no typec ports yet (is the SSAM USB-C node registered? dmesg | grep -i ucsi)"
