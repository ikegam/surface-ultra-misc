# lid: keep running with the panel off when the lid closes on AC

(日本語: [README_jp.md](README_jp.md))

On AC, closing the lid keeps the machine running (CPU and GPU stay up, e.g. for long jobs or SSH)
and switches the built-in panel off. On battery the lid still suspends.

- logind: Omarchy's `30-lid-external-power.conf` already sets `HandleLidSwitchExternalPower=ignore`
  and `HandleLidSwitch=suspend`. Remove any local override that sets the AC case to `suspend`, then
  `sudo systemctl reload systemd-logind` (no logout needed).
- Hyprland: Omarchy's lid bind only locks and handles external displays; with no external display
  the internal panel stays lit. `n1x-lid` wraps `omarchy-system-lid-close/open` and turns eDP-1
  off/on with DPMS.

## Install

```
install -m755 n1x-lid ~/.local/bin/n1x-lid
```

Append to `~/.config/hypr/bindings.lua`, then check `hyprctl configerrors`:

```lua
o.rebind("switch:on:Lid Switch", nil, "n1x-lid close", { locked = true })
o.rebind("switch:off:Lid Switch", nil, "n1x-lid open", { locked = true })
```

Tested 2026-12-29: lid closed 4.5 h overnight on AC, no suspend, panel off, cool (skin 35 °C).
