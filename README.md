# surface-ultra-misc

(日本語: [README_jp.md](README_jp.md))

Small pieces for running Linux on the Microsoft Surface Laptop Ultra (NVIDIA N1X SoC, arm64).
The camera lives in its own repository, [surface-ultra-camera](https://github.com/ikegam/surface-ultra-camera).

Unofficial; not affiliated with Microsoft, NVIDIA or MediaTek. Tested on Omarchy (linux-omarchy 7.3-3 and 7.3.6-20; see [Kernel updates](#kernel-updates)).

## Before updating the firmware (UEFI)

**Surface firmware updates cannot be rolled back. Read [`firmware/`](firmware/README.md#behaviour-by-uefi-version) first.**
It has a table of what each UEFI version did for Linux and how to apply an update on a dual-boot machine
(Secure Boot must be on while Windows applies the capsules). In short, as of 2026-12-29:

- **8.53.1 + SAM 6.68.146 (latest): recommended.** Linux boots, no failed sleep in the first 27, the fan stops at idle.
  No public report says "don't update".
- 8.29.0: works, but sleeps longer than about 10 h did not come back (`wake-timer/` works around it).
- 7.3.0: lid-closed sleep on battery died 4 of 4 times.
- Every version: boot through GRUB (Limine resets the machine on 7.1.0 and 8.29.0); the NPU still does not answer.

## Highlight: the Windows speaker sound

**[`windows-audio/`](windows-audio/) is the biggest piece here.** It brings back the speaker sound of Windows: Microsoft's
Surface APO chain re-implemented (EQ, volume-dependent loudness, 8-band DRC, band limiters), and your own copy of D's spatial-audio DLL
running unchanged and natively through a small PE loader (surround and speaker virtualizer). Linux was about 15–19 dB short in the bass and 20 dB in
the treble before; now it matches the Windows recording. Everything is read from your own Windows partition at install time.

## Credits

This builds on teo-casares' work bringing Omarchy up on this machine:
[the Gist](https://gist.github.com/teo-casares/8b64949638e1952602a7f435bb34d5b8) (kernel patches, DKMS modules,
services) and [omacom/omarchy discussion #15885](https://github.com/omacom/omarchy/discussions/15885).
Start there; the pieces below assume that setup.

| Directory | What | Relation to teo-casares' work |
|---|---|---|
| [`als/`](als/) | ambient light sensor driver | independent |
| [`thermal/`](thermal/) | SoC power / skin temperature control (CPU and GPU limits, two profiles), Tj safety net | independent; complements their fan daemon, and reads the SSAM temperature sensors registered by `ssam-helper` |
| [`ssam-helper/`](ssam-helper/) | stock SSAM + helper modules | **their approach** (described in the discussion), implemented independently |
| [`backlight/`](backlight/) | automatic brightness | independent service for the NVIDIA driver's backlight (Omarchy 4.6.0rc2 and later); for older setups, **a patch to their `n1x-edp-backlight`** (the script is not copied here) |
| [`power-button/`](power-button/) | power button driver | independent driver; the cause of the phantom "Volume Down" (floating `MSHW0040` pins) was found by them |
| [`suspend/`](suspend/) | no wakeups with the lid closed; keys dead right after resume | the lid hook is **their approach** (described in the discussion), implemented independently, with the touchpad and power button added; the NVIDIA part is independent |
| [`sapd-lps0/`](sapd-lps0/) | sends the Surface-specific Modern Standby notifications around suspend (experimental; did not stop the long-sleep resets, see `wake-timer/`) | independent |
| [`osi-idle/`](osi-idle/) | CPU idle and s2idle in PSCI OS-initiated mode, as Windows runs the SoC (experimental; did not stop the long-sleep resets, see `wake-timer/`) | independent |
| [`sleep-debug/`](sleep-debug/) | suspend diagnostics: last PM phase in a UEFI variable, boot-time report, per-suspend log | independent |
| [`wake-timer/`](wake-timer/) | wakes the machine every two hours in s2idle, so a sleep of ten hours or more does not reset it (one 19.3 h sleep survived so far) | amurgola's `n1x_wake_timer`, DMI match changed |
| [`nvme-s2idle/`](nvme-s2idle/) | shuts the SSD down for suspend; without it every sleep on Linux 7.3.6+ draws about 13 W | independent (kernel parameter, and a patch proposed for the Omarchy kernel) |
| [`keyboard/`](keyboard/) | Caps Lock lag; repeated keys through a key remapper; backlight (idle off, fix for dark after resume/lid open) | independent |
| [`wifi-powersave/`](wifi-powersave/) | Wi-Fi power save on battery only | independent |
| [`display-power/`](display-power/) | Built-in panel at 60 Hz + VRR on battery, 120 Hz on AC; notes on the wide-gamut and HDR tests (HDR breaks the backlight until reboot) | independent |
| [`usb-c/`](usb-c/) | USB-C port, PD and charger info (UCSI over the EC) | driver from Force67's NixOS module (GPL-2.0), unchanged |
| [`touchpad/`](touchpad/) | touchpad haptic intensity and click force | independent (Force67 found the control first) |
| [`chrome-video/`](chrome-video/) | Hardware video decode in Chrome (two flags) | pairs with the battery GPU cap in `thermal/` |
| [`power-notes/`](power-notes/) | Battery measurements and open power leads (notes) | — |
| [`audio-jack/`](audio-jack/) | headphone jack detection | independent (upstream Realtek driver) |
| [`windows-audio/`](windows-audio/) | **the Windows speaker sound: Surface APO chain (re-implemented) + your own copy of D's spatial-audio DLL run natively** | independent |
| [`speaker-amp/`](speaker-amp/) | speakers: run the amps' DSP firmware and tuning from Windows | independent; works with their audio setup (UCM profile, `n1x-sdw-settle`) |
| [`speaker-tuning/`](speaker-tuning/) | speakers: bass enhancer and limiter as a PipeWire filter (optional) | independent |
| [`sdw-frame/`](sdw-frame/) | speakers, headphones and microphone at the same time (wider SoundWire frame) | **a patch to their `n1x-surface-audio`** (`soundwire-mtk`; the source is not copied here) |
| [`gpu-power/`](gpu-power/) | notes and probes on NVIDIA power management (nvidia-powerd, RATED_TDP) | independent |
| [`firmware/`](firmware/) | applying Surface firmware updates on a dual-boot machine, snapshot/compare tools, what each update changed for Linux | independent |
| [`lid/`](lid/) | lid closed on AC: keep running with the panel off (battery still suspends) | independent |
| [`health-check/`](health-check/) | `n1x-check`: one command that checks the Surface-specific parts (modules, audio, cameras, sleep, sensors) | independent |

## Kernel updates

Tested on linux-omarchy 7.3-3 and, since 2026-12-01, 7.3.6-20 (Omarchy 4.6.0rc2). What the update to 7.3.6-20 needed
on the author's machine:

- **teo-casares' `n1x-surface-audio` (patched `soundwire-mtk`) refuses to build.** Its guard compares the stock
  driver's srcversion, and the stock driver changed (it gained the HP OmniBook X 14 topology; nothing for the
  Surface). The Gist's `surface-ultra-mach.patch` still applies to the new stock `mtk-sdw-mach.c`. Take the new stock
  sources of `drivers/soundwire/mediatek/`, apply that patch and set the guard to the new stock srcversion
  (`7592F1C9B40DDD2FAE277A7` for 7.3.6-20). Do this before the update: Omarchy's hook rebuilds DKMS modules from
  `/usr/src` during it.
- **DKMS versions must not contain a hyphen.** Omarchy's pacman hook splits `/usr/src/<name>-<version>` at the last
  hyphen, so `n1x-rt1320-sdw/7.3-surface1` and `n1x-rt721-sdca/7.4-rc1` were not rebuilt. They are now
  `7.3.surface1` and `7.4rc1`; `install.sh` removes the old names.
- **NVIDIA.** Omarchy's `nvidia-open-dkms 620.73.04-2` lets this GPU go through system suspend
  ([omarchy-pkgs #3898](https://github.com/omacom/omarchy-pkgs/pull/3898)); no local patch is needed any more.
- **Boot splash.** Omarchy replaced Plymouth with its own splash, which honours `plymouth.enable=0` (Plymouth's
  initramfs hook did not). Remove that parameter from a hand-written GRUB entry to get the graphical disk prompt back.
- All other modules here built and loaded unchanged.

**Omarchy 4.6.0 (2026-12-05), linux-omarchy 7.3.6-29.**

- **Reinstall `dkms` after the update.** 4.6.0 replaces `nvidia-open-dkms` with the prebuilt
  `linux-omarchy-nvidia-open` and then removes `dkms` as an orphan. The modules already built for the running kernel
  stay, so the machine boots, but the next kernel update would not rebuild any module from here (keyboard, audio,
  camera). `sudo pacman -S --asexplicit dkms` keeps it.
- **`nvme.quirks` is no longer needed.** 7.3.6-29 carries a DMI quirk for this machine (patch `1119`) that shuts the
  SSD down for suspend-to-idle. Checked here with a short suspend without the parameter (suspend succeeded, SSD
  re-initialised on resume). A 16.7 h sleep on battery drew about 0.7 W.
- The `soundwire-mtk` srcversion guard and all modules here built unchanged for 7.3.6-29.

**Omarchy 4.6.1 (2026-12-10), linux-omarchy 7.3.6-47, NVIDIA 620.85.02.**

- Nothing to do here: the `soundwire-mtk` srcversion guard passed (the stock driver is unchanged) and all twelve
  DKMS modules built for 7.3.6-47. The `95-n1x-extract-uki` hook refreshed `/boot/n1x` by itself.
- **Suspend still works with 620.85.02.** Sleep on battery draws 0.69-0.72 W, as before, and the wake timer's
  2-hourly wake and re-suspend works. (One sleep measured 1.8 W: it started with the charger attached but not
  charging, and the charger was pulled during the sleep. Sleep with the charger attached was always higher.)
- 7.3.6-30 and later lock the kernel down when Secure Boot is on, and then refuse unsigned modules, which includes
  every DKMS module here. With Secure Boot off (as on the author's machine) nothing changes.
- **Resume shows no lock screen for about 15 s, then the screen goes dark.** After every resume the NVIDIA driver logs
  two `Flip event timeout on head 0`, each stalling the compositor for 3 s, and the lock screen does not show. Omarchy's
  lock blanks the display 15 s after a resume without input (`resumeMs` in `plugins/lock/Service.qml`), so the
  backlight comes on, goes off, and comes back on at a key press. Press a key after opening the lid. The flip
  timeout fix ([omarchy-pkgs #4350](https://github.com/omacom/omarchy-pkgs/pull/4350)) came after 7.3.6-47.

**Hot sleep since Linux 7.3.6, with a workaround.** From the first 7.3.6-based kernel (linux-omarchy 7.3.6-1) every
suspend is "hot": the SoC enters Standby-DRIPS but is woken every 0.5 s for the whole sleep, about 13 W where a normal
sleep takes under 1 W. The cause is the SSD: up to 7.3.5 the NVMe driver shut the drive down for suspend-to-idle,
because `pm_suspend_via_firmware()` was true there by accident, and since 7.3.6 (`4785d5faa935` "PM: suspend: Do not
call suspend_ops->begin()/end() for s2idle") it keeps the drive alive. Forcing the old behaviour fixes it: boot with
`nvme.quirks=<vendor>:<device>:simple_suspend` for your SSD (`1e0f:0033` for the KIOXIA EXCERIA PLUS G4 here; see
`lspci -nn`). Found by booting the prebuilt kernels 7.3-3 to 7.3.6-20 one by one; details and tools in
[`sleep-debug/`](sleep-debug/). The author's machine runs 7.3.6-20 with that parameter: one DRIPS entry for the whole sleep again, with NVIDIA and
all modules here loaded.

## Dropped

- `usb4/` (2026-11-12): linux-omarchy keeps a tunnel root port awake while a dock's PCIe tunnel runs through it
  (patch `1105`, already in 7.3-3), so the udev rule that kept all three ports on is no longer needed.
- The `soc_button_array` blacklist from `power-button/install.sh` (2026-11-12): the kernel skips `MSHW0040` itself.

If you installed them: `sudo rm -f /etc/udev/rules.d/75-n1x-usb4-tunnel-pm.rules /etc/modprobe.d/n1x-no-soc-button-array.conf`

## License

GPL-2.0 (see LICENSE). The spi-hid sources in `als/` come from the spi-hid series carried by linux-omarchy
(Microsoft, Google, Semihalf and others); each modified file says what was changed.
The rt721-sdca sources in `audio-jack/` are Realtek's (GPL-2.0-only), copied unmodified from Linux v7.4-rc1.
