#!/usr/bin/env bash
# Bass enhancer and limiter for the Surface Laptop Ultra's built-in speakers, as a PipeWire
# filter-chain (a smart filter in front of the speakers).
#
#   ./install.sh                 install and restart PipeWire
#   ./install.sh --no-restart    install; takes effect at the next login
set -euo pipefail
cd "$(dirname "$0")"
. ./common.sh

[ "$(cat /sys/class/dmi/id/product_name 2>/dev/null)" = "Microsoft Surface Laptop Ultra" ] ||
    die "this is for the Microsoft Surface Laptop Ultra"

missing=
for p in lsp-plugins.lv2 calf.lv2; do
    [ -d "/usr/lib/lv2/$p" ] || missing="$missing $p"
done
[ -z "$missing" ] || die "missing LV2 plugins:$missing; install them with: sudo pacman -S --needed lsp-plugins-lv2 calf"

remove_old
install -D -m 644 "$CONF" "$DST/$CONF"
echo "installed $DST/$CONF"
if [ "${1:-}" = --no-restart ]; then
    echo "Takes effect at the next login (or: systemctl --user restart pipewire pipewire-pulse wireplumber)."
    exit 0
fi
restart_audio
sleep 2
# Keep the speaker itself as the default output; selecting the filter's sink too stacks two volumes.
pactl set-default-sink alsa_output.platform-mtk_sdw_mc.HiFi__Speaker__sink 2>/dev/null || true
