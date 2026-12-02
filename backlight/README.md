# backlight: automatic brightness

(日本語: [README_jp.md](README_jp.md))

Part of [surface-ultra-misc](../README.md).

`n1x-auto-brightness` sets the screen brightness from the ambient light sensor. It writes the NVIDIA driver's own
backlight (`/sys/class/backlight/nvidia_0`, which Omarchy's brightness keys and slider use since 4.6.0rc2) and
follows Windows' lux -> nits curve for this machine. The sensor is the IIO device `als` behind the sensor hub
(`n1x-spi-hid`).

- A change you make with the keys or the slider is kept as an offset on top of the curve and saved across restarts.
- It moves in 1 % steps, at most 5 % a second, and ignores differences under 3 %.
- It does nothing while the lid is closed, and a sleep hook stops it for the suspend. On 2026-12-02 a lid-close
  suspend got stuck before the tasks were frozen, 3 s after the lid closed, while the first version was dimming
  for the dark sensor; the machine stayed awake in a bag. A backlight write racing the NVIDIA driver's suspend is
  the suspected cause, not a proven one.
- `echo 0 | sudo tee /var/lib/n1x-auto-brightness/auto` turns it off, `1` on again.
- The driver maps 0-100 to 20-400 nits, so the curve tops out at about 2,000 lux.

```sh
sudo ./install.sh
```

`install.sh` also stops and disables teo-casares' `n1x-edp-backlight` if it is installed. That daemon sets the
panel's luminance itself and puts its own level back whenever the driver changes it, so with Omarchy 4.6.0rc2 the
keys and the slider appeared to be overridden. `sudo ./uninstall.sh` removes the service.

## Older setup

`n1x-edp-backlight-auto.patch` adds the same automatic brightness to `n1x-edp-backlight` (get the script from
[their Gist](https://gist.github.com/teo-casares/8b64949638e1952602a7f435bb34d5b8); the patch header has the
commands). Use it only on a system whose brightness keys drive that daemon's LED (`nvidia_0::lcd_backlight`), that
is, before Omarchy 4.6.0rc2.
