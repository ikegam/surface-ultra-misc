# speaker-amp: Windows amp DSP firmware and tuning

(日本語: [README_jp.md](README_jp.md))

Part of [surface-ultra-misc](../README.md).

The speakers sound flat and thin on Linux compared with Windows. The two RT1320 amplifiers have a DSP, and on
Windows the Realtek driver loads it with firmware and a Surface-specific tuning (EQ, speaker protection, the
left/right voicing). Linux runs the amps without it. The kernel's `rt1320-sdw` driver can load both
(`realtek/rt1320/rt1320_<vendor>_<product>_<sku>.dat` and `rt1320_RAE_...dat`), but no such files exist for
this machine, and Microsoft/Realtek don't ship them for Linux.

This directory builds them **from your own Windows install** and changes the driver so they load by themselves:

- `extract.py` reads `RTKDAT_10EC.dat` from the Realtek SDCA driver package in the mounted Windows partition. That
  file is a password-protected ZIP, obfuscated with a byte-chained XOR; the key and the password are found in your
  copy of `RtkSdcaXu.sys`. For this machine (SUBSYS `0x308E10EC`) the driver uses the `Nocturne_A` set:
  four DSP code images, two DSP parameter blocks, and one RAE tuning per amp (`FWFiles_20` for SoundWire unique
  ID 0, `FWFiles_22` for ID 2). **No Realtek or Microsoft data is in this repository**, and the generated files stay
  in `/usr/lib/firmware/updates/realtek/rt1320/`.
- `module/` is `rt1320-sdw` from Linux v7.3 with `surface-rt1320.patch` (DKMS, `BUILD_EXCLUSIVE_KERNEL` `^7\.3\.`):
  - starts the DSP the way Realtek's Windows driver does for this machine (found by static analysis of
    `RtkSdcaXu.sys`): hold the amp, fully reset the DSP (back to ROM, clock and core resets pulsed; skipped on a
    freshly powered amp, `0xd613` = 0), download the
    code, send the AFX parameter blocks with their header last, run, wait for the `0x3fc2bfc4` handshake, then the
    post-start setup. The stock Linux sequence starts the DSP only if it was left in a clean state; the amps keep
    power across reboots and even power-off, so after a SoC crash in s2idle it never came up again;
  - keeps mixer writes away from the amps while that runs: UCM enabling the speakers when PipeWire starts made the
    start fail;
  - loads the DSP firmware and the RAE tuning 10 s after the card is up (after the boot-time `n1x-sdw-settle` bus
    reset; the `alsactl` restore of `DSP FW Update` goes through the same delayed path), one amp at a time, and
    again after resume (upstream only reloads the firmware, so the tuning was lost);
  - a per-amp RAE file (`..._<unique id>.dat`), since left and right differ;
  - trusts a DSP that reports itself running only if its mailbox is idle, and keeps it bypassed (stock sound) if it
    does not start, logging the DSP registers.
  - sends a 2-channel microphone capture on DP8 only. Stock code always adds DP8 + DP10 (4 channels), but the bus
    reserves room for 2: DP10 then overlaps the speaker data when the microphone starts first (a call), giving a
    data bus clash, crackle and one amp dropping out. The host only ever read DP8, so the mic sound is unchanged.
  - never re-inits a live DSP, as on Windows: the DSP is stalled before the init preset (module load, reload) and at
    remove. Keeps the amp function in PS0 from the DSP download through the RAE load, waits for PDE23 up to the
    ACPI maximum (8 s) there and skips the load if it doesn't get there, then gives PDE23 back to what DAPM last
    asked for (stock code always ended in PS3). Note: with `0xc081` bit 2 clear (idle in PS3, fresh amp) `0xf01e`
    and DSP RAM read back `0xdeadbeef`; that alone is not a broken DSP.
  - checks at every playback start that both DSPs run (the registers go to the log as `dsp at playback:`). After a
    long runtime suspend one amp's DSP was sometimes not running, and the stereo image moved to the other side. If
    it is not running, the driver sends a uevent (`RT1320_DSP=lost`), and the udev rule `61-surface-ultra-amp.rules`
    power-cycles the amps through the sleep hook below (at most once per 10 min). An amp whose DSP FW did not
    start at card bind (`DSP FW did not start, keeping the DSP bypassed`) is checked too: before 2027-01-02 it was
    skipped, and after one boot the right amp played without its DSP, out of step with the left.
  - sends the same uevent when an amp does not reach PS3 after playback stops (`PDE to PS3 is NOT ready`). Such an
    amp stays in PS0 at every stop from then on, with a running DSP (`0x3fc2bfc4` = 5 or 7 instead of 3), so the
    check at playback start passes; that speaker buzzes or crackles until the amps are power-cycled (seen on both
    amps since 2026-12-02, cause unknown).
  - module option `silence_detect` (-1 = preset, on; 0 = off; 1 = on; applies at once). With the amps' silence
    detection on, after ~15 s of digital silence one amp came back ~2.5 s after the other. `install.sh` sets
    `silence_detect=0` in `/etc/modprobe.d/n1x-rt1320-silence.conf`.
  - module option `acpi_init` (experimental, off by default; read at the amp's first init): writes the ACPI SDCA
    initialization table (`mipi-sdca-function-initialization-table`, 3680 writes per amp) instead of the driver's
    init preset, in the order upstream's for-next driver uses for the MSI Stealth 16 AI+: soft reset, wait for the
    MCU, write the DSP parameter area (`0x1000xxxx`) in PS0, then PS3. The amps end in the state Windows checks
    (`0xc5d1` = 0x85, `0xd486` = 0x43) and the DSP starts, but on this machine the left and right speakers then tick
    in turn (2026-11-15 and 2026-12-16), so it stays off. `acpi_init_keep_dd08` (default on) leaves
    `0xdd08`-`0xdd0b` out of the table; that did not stop the ticking.
  - keeps the DSP SRAM (`0x10000000`-`0x10008fff`, `0x1000c000`-`0x1000cfff`, `0x1000d800`-`0x1000dfff`) out of the
    register cache, as upstream eb169cc54b87 ("ASoC: rt1320: make SRAM registers readable to stop being cached")
    does. Before, the preset's 37 SRAM writes were cached and written again over the running DSP at every bus
    re-attach. The RAE tuning window `0x1000d000`-`0x1000d7ff` stays cached on purpose.
- `surface-ultra-amp-sleep` (systemd-sleep hook, installed to `/usr/lib/systemd/system-sleep/`) powers the amps
  off for s2idle, as Windows does with `CNT0._PS3`. Linux never runs it, so the amps stayed powered through sleep
  and the DSP could come back broken. Before sleep it stops PipeWire, unbinds the card, unloads the amp driver and
  holds the amp LDO enables (GPIO 47/74) low. After resume it powers the amps up, rebuilds the card, waits until
  both amps run the DSP firmware, then starts PipeWire and restarts the desktop portals. The speakers are silent
  for ~20-25 s after resume.
  **Switched off on the author's machine since 2026-11-24** (`sudo chmod -x` on the installed hook) while s2idle
  resets are investigated: in the days it was in use the reset rate was higher (see [`osi-idle/`](../osi-idle/);
  not shown to be the cause). Known bug: the resume step runs as a transient unit with a fixed name, so a second
  suspend within ~30 s of a resume finds the unit still loaded (`Unit surface-ultra-amp-resume.service was already
  loaded`) and the amps are not set up again before the next sleep.
  With the hook off, the amps stay powered through sleep again, and on 2026-11-26 both DSPs were found not
  running at playback (left/right skew). The udev recovery used to run this same file, so `chmod -x` had switched
  it off as well; it now runs its own copy, `/usr/local/sbin/surface-ultra-amp-recover`.
- With the playback-start check, the speaker no-suspend rule ([`speaker-tuning/no-suspend.sh`](../speaker-tuning/no-suspend.sh)) is no longer needed:
  the speakers may suspend again, which saves ~0.8 W at idle.
- `amp-power-cycle.sh` (rescue, normally not needed) power-cycles both amps through their LDO enables, as ACPI
  `CNT0._PS3`/`_PS0` do on Windows (GPIO 74 = amp 1, GPIO 47 = amp 2); Linux never calls those. Use it when the
  speakers crackle or drop out after a bus error: a module reload alone leaves the amps in that state. Module
  options can follow: `auto_dspfw=0` brings the amps up without the DSP FW (ROM path), e.g. for an A/B
  comparison. The automatic recovery is held off while it runs. With `auto_dspfw=0` the driver no longer loads
  the FW when alsactl restores the "DSP FW Update" control at card bind (2026-12-13); `speaker-amp-gain` still
  loads it when the speaker opens, so bypass that hook for a DSP-off test.
- `speaker-amp-gain` also sets the amps' channel routing as Windows does (left amp `L,L`, right amp `R,R`; the
  driver default `L,R` on both collapses the stereo image to the middle).
- `speaker-amp-gain`: their UCM profile caps the amp gain at 75 (-9 dB) because no speaker protection was loaded.
  `install.sh` adds one `exec` line to that profile (backup kept) which raises it to 85 (-1.5 dB) only while both
  amps run the DSP firmware.

```
cd speaker-amp
sudo ./install.sh            # firmware + DKMS driver + sleep hook, then rebuilds the sound card
sudo ./install.sh --no-reload  # same, takes effect at the next boot
./status.sh                  # DSP FW / tuning / gain of both amps
sudo ./uninstall.sh
```

The Windows partition doesn't need to be mounted: `install.sh` mounts it read-only for the extraction and
unmounts it again (or pass a Windows directory). The firmware only has to be extracted once; later runs keep it
if no Windows install is found. The very first load after
`install.sh` can fail if the amps were used with an earlier attempt; a reboot fixes that.
