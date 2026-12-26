# shellcheck shell=bash
# Shared by install.sh, uninstall.sh and no-suspend.sh.

CONF=surface-ultra-speaker.conf
DST=${XDG_CONFIG_HOME:-$HOME/.config}/pipewire/pipewire.conf.d
# Left by the earlier version of install.sh, which converted the Windows D tuning.
OLD_CACHE=${XDG_CACHE_HOME:-$HOME/.cache}/surface-ultra-misc/speaker-tuning

die() { echo "error: $*" >&2; exit 1; }

# The cache of the earlier version
remove_old() {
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
