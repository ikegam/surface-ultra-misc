# shellcheck shell=bash
# Shared by install.sh, uninstall.sh and no-suspend.sh.

CONF=surface-ultra-speaker.conf
DST=${XDG_CONFIG_HOME:-$HOME/.config}/pipewire/pipewire.conf.d
# Left by the earlier version of install.sh, which converted the Windows Dolby tuning.
OLD_CACHE=${XDG_CACHE_HOME:-$HOME/.cache}/surface-ultra-misc/speaker-tuning

die() { echo "error: $*" >&2; exit 1; }

# Filters made from the Dolby tuning by the earlier version (Dolby_<profile>.conf + .irs)
remove_old() {
    local f
    for f in "$DST"/Dolby_*.conf "$DST"/Dolby_*.irs; do
        [ -f "$f" ] && rm -f "$f" && echo "removed $f"
    done
    rm -rf "$OLD_CACHE"
}

# Restarting PipeWire leaves screen sharing broken until the portals are restarted too.
restart_audio() {
    echo "Restarting PipeWire (sound cuts out for a moment)..."
    systemctl --user restart pipewire pipewire-pulse wireplumber
    local unit
    for unit in xdg-desktop-portal-hyprland xdg-desktop-portal; do
        if systemctl --user -q is-active "$unit"; then
            systemctl --user restart "$unit"
        fi
    done
}
