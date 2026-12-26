#!/bin/bash
# Install the Windows speaker sound: Surface APO chain (re-implemented) + real D (your DLL, run natively by peload).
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
EXTD=$(pick 'd3_ext_rtk_nv.inf_arm64_*')
XML=$(ls "$EXTD"/SOUNDWIRE_SDCAFUNCTION_*FUNC_1320*.xml 2>/dev/null | head -1)
if [ -n "$XML" ]; then "$HERE/d/d_profiles.py" "$XML" "$D/d-props.txt" "$D"
else echo "   (no D tuning XML found: only the profile last used on Windows)"; fi
# start with the profile Windows used last, unless one was chosen here already
if [ ! -s "$C/d-profile" ] && [ -f "$D/d-profiles.txt" ]; then
	while read -r p; do cmp -s "$D/d-props-$p.txt" "$D/d-props.txt" && { echo "$p" > "$C/d-profile"; break; }; done < "$D/d-profiles.txt"
fi

echo "== D plugin (peload: runs the DLL natively)"
gcc -O2 -ffixed-x18 -fPIC -shared -Wall -Wno-unused-parameter -Wno-misleading-indentation \
	-o "$L/d_apo.so" "$HERE/d/native/peload.c" "$HERE/d/native/d_apo.c" -lpthread

echo "== PipeWire chain, volume follower, services"
for f in "$HERE"/pipewire/*.conf; do sed "s|@LIB@|$L|g" "$f" > "$FC/$(basename "$f")"; done
install -m755 "$HERE/bin/surface-apo-volume" "$HERE/bin/d-profile" "$HOME/.local/bin/"
[ -f "$C/offset_db" ] || echo 18 > "$C/offset_db"
install -m644 "$HERE"/systemd/*.service "$HOME/.config/systemd/user/"
old=$HOME/.config/pipewire/pipewire.conf.d/surface-ultra-speaker.conf
[ -f "$old" ] && mv "$old" "$old.disabled-by-windows-audio" && echo "   (disabled the older speaker filter; it goes away at the next PipeWire restart)"
systemctl --user daemon-reload
# remove the separate D service of older installs
systemctl --user disable --now d-real.service 2>/dev/null || true
rm -f "$HOME/.config/systemd/user/d-real.service" "$HOME/.local/bin/d-real" "$FC/30-d-real.conf"
systemctl --user enable surface-apo.service surface-apo-volume.service >/dev/null
systemctl --user restart surface-apo.service; sleep 4
systemctl --user start surface-apo-volume.service; sleep 4
pactl set-default-sink d_real 2>/dev/null || true
echo "done. Output: \"Speakers (Windows + D)\". To tidy the Omarchy audio menu (hide the bare"
echo "speaker while the chain runs):"
echo "  sudo mkdir -p /usr/share/omarchy-platform && sudo install -m644 $HERE/omarchy/audio.json /usr/share/omarchy-platform/audio.json"
