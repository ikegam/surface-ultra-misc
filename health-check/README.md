# health-check

`n1x-check` checks that the Surface Laptop Ultra specific parts of an Omarchy install work, and prints PASS / WARN / FAIL per item. It needs no root and changes nothing.

```
ln -s "$PWD/n1x-check" ~/.local/bin/n1x-check
n1x-check        # summary
n1x-check -v     # also the details of some checks
```

It exits with status 1 when any check fails.

## What it checks

| Section | Checks |
|---|---|
| System | kernel, failed services, suspend mode s2idle |
| Out-of-tree modules | DKMS packages installed for the running kernel, nothing held back by `n1x-dkms-guard`, base modules loaded (FAIL) and the optional ones from this repo (WARN), the patched drivers are the DKMS builds |
| Display and GPU | NVIDIA driver and power state, panel backlight, NVIDIA flip timeouts this boot |
| Input and sensors | keyboard, touchpad, touchscreen, power button, lid switch, ambient light sensor, keyboard backlight |
| Battery, fan, thermals | battery and AC through SSAM, fan speed, `n1x-thermald` |
| Audio | both RT1320 amps run the DSP firmware and tuning ([`speaker-amp/`](../speaker-amp/)), SoundWire frame 48x4 ([`sdw-frame/`](../sdw-frame/)), speaker sink and filter, internal microphone, amps stuck in PS0 this boot |
| Cameras | video devices, both cameras in PipeWire |
| Network | Wi-Fi, Bluetooth |
| Sleep | sleep hooks, s2idle guard ([`wake-timer/`](../wake-timer/)), last sleep, sleeps that kept leaving the deepest state in the last 7 days |
| Kernel errors | error lines this boot, with the known harmless noise filtered |

Parts you did not install show up as WARN, not FAIL. The amp sleep hook counts as fine both on and off (`chmod -x`).

Run it after a kernel, Omarchy or firmware update.
