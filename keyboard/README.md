# keyboard: Caps Lock lag, backlight

(日本語: [README_jp.md](README_jp.md))

Part of [surface-ultra-misc](../README.md).

The built-in keyboard's LED sits behind slow HID-over-I2C writes, and every write made by the `kbd-capslock` LED
trigger to follow the key state delays Caps Lock itself. `73-surface-capslock-led.rules` sets the trigger of the
built-in keyboard's Caps Lock LED to `none`. The LED no longer lights, but the lag is gone.

```
cd keyboard
sudo ./install.sh      # applies at once; no reboot
sudo ./uninstall.sh
```

**Repeated keys through a key remapper.** On this keyboard a key release sometimes arrives very late (hundreds of
ms), only about 15 ms before the next key press (cause under investigation; the handling of GPIO interrupt EINT 139 is
suspected). A raw capture of the keyboard had no press shorter than 20 ms, but keyd's virtual keyboard showed several
3-17 ms presses, which looked like repeated keys. Do remaps such as Caps→Ctrl with Hyprland (`kb_options =
ctrl:nocaps`, key bindings) instead of keyd.

## Backlight

`surface-kbd-backlight` (systemd service) exposes the keyboard backlight as the LED `surface::kbd_backlight`
(levels 0-3, so brightness keys and `brightnessctl` work). It talks to the keyboard's hidraw node only (HID
045E:0CC7, reports 0xD5/0xD6) and never grabs the keyboard.

- **Idle off**: dark after 30 s without a key press, back on at the next key (~0.3 W).
- **Re-send after resume and lid open**: after s2idle, and after a lid close without suspend (on AC the lid only
  turns the panel off, see [`lid/`](../lid/)), the firmware keeps its level but leaves the LEDs dark, and the
  backlight key does not bring them back. The service writes 0 and then the level again, which does. If the
  level is 0 at that moment (the lock screen turns it off), it does the same at the next level change within
  10 minutes, which is usually the unlock.

```
cd keyboard
sudo ./install-backlight.sh
sudo ./uninstall-backlight.sh
```
