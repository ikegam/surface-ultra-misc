#!/bin/bash
# Reload the SoundWire master (soundwire-mtk) with a given frame width, without a reboot.
# usage: sudo n1x-sdw-reload [cols]   (or sudo ./sdw-reload.sh [cols] from this directory)
#        cols = 4 (48x4, 9.216 Mb/s) or 0 (ACPI 48x2)
# Speakers, headphones and mics are gone for ~15 s while it runs.
set -u
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
cols=${1:-4}
U=${SUDO_USER:-}
CARD=alsa_card.platform-mtk_sdw_mc
runl() { runuser -u "$U" -- env XDG_RUNTIME_DIR=/run/user/$(id -u "$U") "$@"; }
run() { timeout 5 runuser -u "$U" -- env XDG_RUNTIME_DIR=/run/user/$(id -u "$U") "$@"; }
profile() {
	[ -n "$U" ] || return 1
	if [ "$1" = off ]; then   # not saved, so the next boot still has the card
		local id
		id=$(run pw-cli ls Device 2>/dev/null | grep -B12 "device.name = \"$CARD\"" | grep -oP '^\s*id \K[0-9]+' | tail -n1)
		[ -n "$id" ] && run pw-cli set-param "$id" Profile '{ index: 0, save: false }' >/dev/null 2>&1 && return 0
	fi
	run pactl set-card-profile $CARD "$1" 2>/dev/null
}

touch /run/amp-sleep.recover          # hold off the amp auto-recovery meanwhile
while systemctl -q is-active surface-ultra-amp-recover surface-ultra-amp-resume 2>/dev/null; do sleep 1; done
profile off && echo "card profile off"
sleep 0.5
drv=/sys/bus/platform/drivers/mtk_sdw_mc
[ -e $drv/mtk_sdw_mc ] && echo mtk_sdw_mc > $drv/unbind
sleep 1
rmmod snd_soc_rt1320_sdw 2>/dev/null  # so a newly installed rt1320 module loads too
if ! rmmod soundwire_mtk; then
	echo "!! soundwire_mtk is still in use (refcnt $(cat /sys/module/soundwire_mtk/refcnt)); putting the card back"
	modprobe snd_soc_rt1320_sdw; sleep 2
	echo mtk_sdw_mc > $drv/bind; sleep 3; profile HiFi; rm -f /run/amp-sleep.recover; exit 1
fi
echo "soundwire_mtk unloaded"
modprobe soundwire_mtk frame_cols="$cols" || { echo "!! modprobe failed"; rm -f /run/amp-sleep.recover; exit 1; }
echo "soundwire_mtk loaded with frame_cols=$cols"
for i in $(seq 1 15); do grep -q mt8901 /proc/asound/cards && break; sleep 1; done
sleep 2
sleep 8                               # let both amps finish io_init before PipeWire opens them
if ! profile HiFi; then              # PipeWire probed the card too early: make WirePlumber look again
	runl systemctl --user restart wireplumber; sleep 4
	runl systemctl --user restart xdg-desktop-portal-hyprland xdg-desktop-portal 2>/dev/null
	profile HiFi || echo "!! no HiFi profile; run: systemctl --user restart wireplumber"
fi
rm -f /run/amp-sleep.recover
journalctl -k --since -40s --no-pager | grep -E "frame_cols|frame [0-9]+x" | tail -2
grep -q mt8901 /proc/asound/cards && echo "OK: sound card is back" || echo "!! sound card missing: reboot to recover"
echo "The amps load their DSP FW about 10 s after the card is up; check with speaker-amp/status.sh."
