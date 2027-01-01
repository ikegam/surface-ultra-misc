# touchpad: click feel (haptic intensity, click force)

(日本語: [README_jp.md](README_jp.md))

The Elan 04F3:3358 haptic touchpad has the two standard HID controls behind
Windows' "Touchpad intensity" and "Click force" settings:

| Feature report | Control | Range |
|---|---|---|
| 0x41 | Haptic page, Intensity | 0-100 |
| 0x40 | Digitizer 0xB0, button press threshold | 1-3 (110 / 150 / 190 g) |

```
sudo ./surface-touchpad-haptics                # show (intensity is write-only in this firmware)
sudo ./surface-touchpad-haptics set -i 60      # vibration strength
sudo ./surface-touchpad-haptics set -f 1       # lighter click
```

The firmware default (click force 2) is what Windows ships. On this machine the
difference between intensity 20 and 100 is small. The values are not kept across a
power cycle; nothing re-applies them automatically yet (`apply` reads
`/etc/surface-touchpad.conf` with `intensity=` / `force=` lines, for a boot or
resume hook if you want one).

Force67's NixOS module (github.com/Force67/surface-laptop-ultra) found the
intensity control first; this tool was written independently from the HID
report descriptor.
