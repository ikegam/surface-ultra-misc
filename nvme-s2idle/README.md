# nvme-s2idle: shut the SSD down for suspend, or every sleep is hot (Linux 7.3.6 and later)

(日本語: [README_jp.md](README_jp.md))

Part of [surface-ultra-misc](../README.md).

## The problem

From Linux 7.3.6 on, every suspend-to-idle on the Surface Laptop Ultra is "hot". The SoC enters its deepest state
(Standby-DRIPS) but is woken every 0.5 s for the whole sleep: about 13 W where a normal sleep takes under 1 W, a warm
case and an empty battery in a few hours. Resume works, so it is easy to miss.

The cause is the SSD. With the NVMe drive left in a host-managed low-power state, the SoC's power manager leaves
DRIPS every 0.503 s (firmware wake reason r12 bit 29; Linux sees no interrupt). With the drive shut down for suspend,
the SoC stays in DRIPS.

- Up to 7.3.5 the NVMe driver shut the drive down in suspend-to-idle, because `pm_suspend_via_firmware()` was true
  there on PSCI systems.
- 7.3.6 ended that (`4785d5faa935` "PM: suspend: Do not call suspend_ops->begin()/end() for s2idle").
- The firmware does not ask for D3 either: `\_SB.PCI2.RP0.NVME` has `StorageD3Enable = 0`.

## Workaround: a kernel parameter

Add this to the kernel command line, with the IDs of your SSD (`lspci -nn | grep -i nvme`):

```
nvme.quirks=1e0f:0033:simple_suspend
```

`1e0f:0033` is the KIOXIA EXCERIA PLUS G4. After replacing the SSD, change the IDs.

## Fix: a kernel patch

[`1119-nvme-pci-shut-the-drive-down-for-suspend-to-idle-on-the-Surface-Laptop-Ultra-and-ProArt-P16.patch`](1119-nvme-pci-shut-the-drive-down-for-suspend-to-idle-on-the-Surface-Laptop-Ultra-and-ProArt-P16.patch)
sets the same quirk by DMI, whatever drive is fitted, for this machine and the ASUS ProArt P16, whose owner found the
same problem independently on the same day. It applies to Linux 7.3.6 and is proposed for the Omarchy kernel
([omarchy-pkgs #4271](https://github.com/omacom/omarchy-pkgs/pull/4271)). Compile-tested; the quirk itself was
tested through the parameter above.

## How it was found

The prebuilt Omarchy kernels were booted one at a time with [`../sleep-debug/kernel-try.sh`](../sleep-debug/) and a
20 s suspend measured with `hot-sleep-bisect.sh` (DRIPS entries from the firmware telemetry):

| kernel | DRIPS entries in the suspend | |
|---|---|---|
| 7.3-3, 7.3-5, 7.3-43, 7.3-80 | 1-2 | good |
| 7.3.6-1, 7.3.6-8, 7.3.6-20 | 32-66, 0.503 s each | hot |
| 7.3.6-20 + `nvme.quirks=1e0f:0033:simple_suspend` | 1 | good |

The first bad build, 7.3.6-1, only rebased the kernel from Linux 7.3 to 7.3.6. Unloading or unbinding Wi-Fi, the
card reader, audio, USB4, the sensor hub, the camera, the EC link and all modules of this repository, and booting
without the NVIDIA driver, made no difference.

Other N1X laptops may be affected in the same way; this was only tested on the Surface Laptop Ultra.
