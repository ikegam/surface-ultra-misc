#!/bin/bash
# Patch teo-casares' n1x-surface-audio (soundwire-mtk) with the frame_cols option, rebuild it,
# set frame_cols=4 for every boot and apply it now. usage: sudo ./install.sh
set -eu
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
cd "$(dirname "$0")"
src=$(ls -d /usr/src/n1x-surface-audio-* 2>/dev/null | head -n1)
[ -n "$src" ] || { echo "n1x-surface-audio (from teo-casares' Gist) is not installed"; exit 1; }
ver=${src##*/n1x-surface-audio-}
if grep -q 'frame_cols' "$src/mediatek/mtk-sdw-core.c"; then
	echo "$src already has frame_cols"
else
	patch -d "$src" -p1 --dry-run -s < soundwire-mtk-frame-cols.patch
	patch -d "$src" -p1 -s < soundwire-mtk-frame-cols.patch
	echo "patched $src"
fi
dkms build --force "n1x-surface-audio/$ver" -k "$(uname -r)"
dkms install --force "n1x-surface-audio/$ver" -k "$(uname -r)"
install -m644 n1x-sdw-frame.conf /etc/modprobe.d/n1x-sdw-frame.conf
install -m755 sdw-reload.sh /usr/local/sbin/n1x-sdw-reload
/usr/local/sbin/n1x-sdw-reload 4
