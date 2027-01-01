# display-power: 60 Hz + VRR on battery

(日本語: [README_jp.md](README_jp.md))

Part of [surface-ultra-misc](../README.md).

The built-in LG panel (3270x2180) offers 120 Hz and 60 Hz, and its EDID declares adaptive sync over 24–120 Hz.
Omarchy runs it at 120 Hz with VRR off all the time. On battery this switches it to 60 Hz with VRR on, so an idle
screen can drop towards 24 Hz; on AC it goes back to 120 Hz without VRR. Measured on battery
(2026-12-28, YouTube playing): 120 Hz 21.8 W → 120 Hz + VRR 21.5 W → 60 Hz + VRR 21.4 W, a small gain but
the lowest every round.

How it works:

- `63-surface-display-power.rules`: udev runs `surface-display-power-trigger` when `ADP1` changes.
- The trigger starts `surface-display-power.service` (a user unit) in each logged-in session; the unit also runs at
  login.
- `surface-display-power` reads `ADP1/online` and sets the mode and `misc.vrr` through `hyprctl eval`. It skips the
  modeset when the panel already runs at the wanted rate.

```
cd display-power
sudo ./install.sh      # applies at once
sudo ./uninstall.sh
```

A Hyprland config reload would put the panel back at the panel/monitors.lua rate. Add this to
`~/.config/hypr/monitors.lua` (after the other `hl.monitor` lines) so a reload picks the rate for the power source:

```lua
-- display-power: 60 Hz + VRR on battery, 120 Hz without VRR on AC
local function surface_on_ac()
  local f = io.open("/sys/class/power_supply/ADP1/online")
  if not f then return true end
  local v = f:read("*l")
  f:close()
  return v == "1"
end
hl.monitor({ output = "eDP-1", mode = surface_on_ac() and "3270x2180@120" or "3270x2180@60", position = "0x0", scale = 1.66667 })
hl.config({ misc = { vrr = surface_on_ac() and 0 or 1 } })
```

The monitor panel's saved choice wins over `monitors.lua`. If the panel has a refresh rate saved for the built-in
panel (`~/.local/state/omarchy/monitors/settings`, first field of the `LG Display` line), clear that field, or pick
the rate in the panel again only after uninstalling.

Note: Chrome survived the switch here, but a modeset has crashed Chromium on this machine before.

## Colour: Windows' Surface profiles

The panel is a 10-bit wide-gamut LGD panel (about Display P3, 1000 nits full screen, 2000 nits peak). Hyprland treats it
as sRGB by default, so sRGB content comes out oversaturated. Windows' default is the "Enhanced" profile. Copy the
profiles from your Windows install (they are Microsoft's, not in this repository):

```
sudo mount -o ro /dev/nvme0n1p3 /mnt/win     # your Windows partition
mkdir -p ~/.local/share/icc
cp /mnt/win/Windows/System32/spool/drivers/color/Surface*.icm ~/.local/share/icc/
```

and give the built-in panel's rule in `~/.config/hypr/monitors.lua` the profile and 10-bit output:

```lua
hl.monitor({ output = "eDP-1", mode = "preferred", position = "0x0", scale = 1.66667,
  bitdepth = 10, icc = os.getenv("HOME") .. "/.local/share/icc/SurfaceEnhanced.icm" })
```

`SurfaceVivid.icm` is Windows' "Vivid"; `SurfaceHDR.icm` is for HDR. `hyprctl monitors` then reports `XBGR2101010`.
