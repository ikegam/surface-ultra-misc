#!/bin/bash
# Install the Windows speaker sound: Surface APO chain (re-implemented) + real D (your DLL, Wine).
# usage: ./install.sh [/path/to/windows/mount]
# Without an argument it uses a mounted Windows partition, or mounts it read-only (udisksctl) for
# the conversion and unmounts it again.
# Run as your normal user. Nothing from Windows is copied into this repository; everything is read
# from your own Windows partition at install time.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
WIN=${1:-}
udisks_dev=
cleanup() { [ -n "$udisks_dev" ] && udisksctl unmount -b "$udisks_dev" >/dev/null 2>&1 || true; }
trap cleanup EXIT
if [ -z "$WIN" ]; then
	while IFS= read -r m; do
		m=$(printf "%b" "$m"); [ -d "$m/Windows/System32" ] && { WIN=$m; break; }
	done < <(findmnt -rn -t ntfs,ntfs3,fuseblk -o TARGET)
fi
if [ -z "$WIN" ]; then
	for dev in $(lsblk -nrpo NAME,FSTYPE | awk '$2 == "ntfs" {print $1}'); do
		m=$(udisksctl mount -b "$dev" -o ro 2>/dev/null | sed -n 's/^Mounted .* at //p' | sed 's/\.$//')
		[ -n "$m" ] || continue
		if [ -d "$m/Windows/System32" ]; then WIN=$m; udisks_dev=$dev; break; fi
		udisksctl unmount -b "$dev" >/dev/null 2>&1
	done
fi
L=$HOME/.local/lib/surface-apo
D=$HOME/.local/share/surface-apo
C=$HOME/.config/surface-apo
FC=$C/pipewire/filter-chain.conf.d
STORE=$WIN/Windows/System32/DriverStore/FileRepository
[ -d "$STORE" ] || { echo "Windows not found at $WIN (mount it, or pass its path)"; exit 1; }
pick() { ls -td "$STORE"/$1 2>/dev/null | head -1; }
mkdir -p "$L/d" "$D" "$FC" "$HOME/.local/bin" "$HOME/.config/systemd/user"

echo "== Surface APO tuning (from your Windows)"
EXT=$(pick 'surfaceapoextension.inf_arm64_*'); SWC=$(pick 'surfaceaposwcinstaller.inf_arm64_*')
JSON=$(ls "$EXT"/SurfaceAPO_*.json | head -1)
"$HERE/surface-apo/surface_apo_tuning.py" "$JSON" "$SWC/SurfaceAPO.dll" "$D/tuning.txt"
gcc -O2 -shared -fPIC -Wall -o "$L/surface_apo.so" "$HERE/surface-apo/surface_apo.c" -lm

echo "== D (your DAPOVR.dll and the parameters Windows wrote)"
D=$(pick 'd3_swc_aposvc_arm64.inf_arm64_*')
install -m644 "$D/DAPOVR.dll" "$L/d/DAPOVR.dll"
"$HERE/d/d_props.py" "$WIN/Windows/System32/config/SYSTEM" "$D/d-props.txt"

echo "== Wine (aarch64)"
if [ ! -x "$L/wine/bin/wine" ]; then
	if [ -n "${WINE_DIR:-}" ] && [ -x "$WINE_DIR/bin/wine" ]; then ln -sfn "$WINE_DIR" "$L/wine"
	else "$HERE/d/build-wine.sh" "$L/wine"; fi
fi
"$L/wine/bin/winegcc" -b aarch64-windows -o "$L/d/dhost.exe" "$HERE/d/dhost.c" -lole32 -loleaut32 -luuid -lpropsys
"$L/wine/bin/winegcc" -b aarch64-windows -shared -o "$L/d/audioeng.dll" "$HERE/d/audioeng.c" "$HERE/d/audioeng.spec"
[ -d "$D/wineprefix" ] || WINEPREFIX=$D/wineprefix WINEDEBUG=-all "$L/wine/bin/wineboot" -i >/dev/null 2>&1

echo "== PipeWire chain, volume follower, services"
for f in "$HERE"/pipewire/*.conf; do sed "s|@LIB@|$L|g" "$f" > "$FC/$(basename "$f")"; done
install -m755 "$HERE/bin/surface-apo-volume" "$HERE/bin/d-real" "$HOME/.local/bin/"
[ -f "$C/offset_db" ] || echo 18 > "$C/offset_db"
install -m644 "$HERE"/systemd/*.service "$HOME/.config/systemd/user/"
old=$HOME/.config/pipewire/pipewire.conf.d/surface-ultra-speaker.conf
[ -f "$old" ] && mv "$old" "$old.disabled-by-windows-audio" && echo "   (disabled the older speaker filter; it goes away at the next PipeWire restart)"
systemctl --user daemon-reload
systemctl --user enable surface-apo.service surface-apo-volume.service d-real.service >/dev/null
systemctl --user restart surface-apo.service; sleep 4
systemctl --user start surface-apo-volume.service d-real.service; sleep 6
pactl set-default-sink d_real 2>/dev/null || true
echo "done. Output: \"Speakers (Windows + D)\". To tidy the Omarchy audio menu (hide the internal"
echo "tap and the bare speaker while the chain runs):"
echo "  sudo mkdir -p /usr/share/omarchy-platform && sudo install -m644 $HERE/omarchy/audio.json /usr/share/omarchy-platform/audio.json"
