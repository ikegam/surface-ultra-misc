#!/bin/bash
# Install the upstream (v7.4-rc1) rt721-sdca codec driver with DKMS and switch to it now.
#   sudo ./install.sh
# The sound card is torn down and rebuilt; audio stops for a few seconds. No reboot needed.
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
# The version has no hyphen: Omarchy's DKMS pacman hook splits /usr/src/<name>-<version> at the last hyphen.
PKG=n1x-rt721-sdca VER=7.4rc1 SRC=/usr/src/$PKG-$VER
for old in 7.4-rc1; do dkms status "$PKG/$old" | grep -q . && dkms remove "$PKG/$old" --all; rm -rf "/usr/src/$PKG-$old"; done
dkms status "$PKG/$VER" | grep -q . && dkms remove "$PKG/$VER" --all
rm -rf "$SRC"; install -d "$SRC"
install -m644 "$here"/{Makefile,Kbuild,dkms.conf,*.c,*.h} "$SRC/"
dkms install "$PKG/$VER"
"$here/reload.sh"
