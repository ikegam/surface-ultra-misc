#!/bin/bash
# Remove the Windows speaker sound and go back to the bare speakers (or the older filter).
set -u
systemctl --user disable --now d-real.service surface-apo-volume.service surface-apo.service 2>/dev/null
rm -f ~/.config/systemd/user/{d-real,surface-apo-volume,surface-apo}.service ~/.local/bin/{d-real,surface-apo-volume}
rm -rf ~/.config/surface-apo/pipewire
systemctl --user daemon-reload
for m in $(pactl list short modules | awk '/module-null-sink/ && /sink_name=d_tap/{print $1}'); do pactl unload-module "$m"; done
old=$HOME/.config/pipewire/pipewire.conf.d/surface-ultra-speaker.conf
[ -f "$old.disabled-by-windows-audio" ] && mv "$old.disabled-by-windows-audio" "$old" && echo "older speaker filter restored (restart PipeWire)"
echo "removed. Kept: ~/.local/lib/surface-apo (Wine, ~1.3 GB) and ~/.local/share/surface-apo (tuning, Wine prefix);"
echo "delete them by hand if you want the space back. Omarchy menu hint: sudo rm /usr/share/omarchy-platform/audio.json"
