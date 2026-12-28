# firmware: Surface firmware updates on a Linux dual-boot

(日本語: [README_jp.md](README_jp.md))

How to apply Microsoft's Surface Laptop Ultra firmware ("System Hardware Update") when Linux is your daily
system, how to check what an update changed, and what each update changed for Linux on this machine.

## Applying an update

Firmware comes only through Windows Update, as UEFI capsules. On a dual-boot machine the first attempt
usually fails silently, so:

1. **Turn Secure Boot ON** in the Surface UEFI (Volume Up + Power). This Surface UEFI erases its Secure Boot
   keys when you turn Secure Boot off (SetupMode=1); choose the Microsoft keys when turning it back on.
   With Secure Boot off (or test signing on), Windows stages the capsules but never hands them to UEFI:
   the firmware devices end up with Code 10, and `LastAttemptStatus` is 0xC0000058.
2. Boot Windows, run Windows Update with the charger connected, and **Restart** (not Shut down). The Surface
   logo with a progress bar means the capsules are being applied.
3. If there was no progress bar: `restage-firmware.cmd` (as administrator) removes the failed firmware
   devices and rescans, then Restart again.
4. **Turn Secure Boot OFF** again, otherwise GRUB does not start.

Firmware cannot be rolled back.

## Checking what changed

```
sudo ./snapshot.sh ~/fw/before    # before the update, in Linux
sudo ./snapshot.sh ~/fw/after     # after it
./compare.sh ~/fw/before ~/fw/after
```

`snapshot.sh` saves DMI, ESRT (per-component firmware versions), boot entries, Secure Boot state, all ACPI
tables (plus a DSDT/SSDT disassembly), dmesg, modules, packages and DKMS state. `compare.sh` lists the
firmware and ESRT versions that changed and the ACPI tables that are new or different. The snapshots
contain your firmware's ACPI tables: keep them local.

## Behaviour by UEFI version

What each firmware did for Linux, on this machine and in public reports (Microsoft's list:
[Surface Laptop Ultra update history](https://support.microsoft.com/en-US/surface/updates/surface-laptop-ultra-update-history)).
Rollback is not possible, so read this before updating.

| | 7.1.0 (factory) | 7.3.0 (200.0.7.0) | 8.29.0 (200.0.9.0) | 8.53.1 + SAM 6.68.146 (200.0.12.0 + 200.0.13.0) |
|---|---|---|---|---|
| Released | shipped | 2026-10-22 | 2026-11-12 | 2026-12-10 / 12-16 |
| Microsoft's notes | | long reboots, flicker, unexpected restarts | speaker crackle/silence after sleep, camera stops, USB4 docks, storage speed | frequent shutdowns, OpenBLAS restarts, ghosting, left speaker after hibernate; SAM: unexpected restarts |
| Linux boot (GRUB) | OK (Limine resets the machine) | OK | OK (Limine still resets) | OK |
| s2idle | works with NVIDIA S0ix (teo) | lid-closed sleep entered **on battery died 4/4** (11-13); AC OK | battery sleeps OK; **sleeps longer than ~10 h never came back** → `wake-timer/` wakes every 2 h | no failure in the first 27 sleeps (wake-timer still on, long sleep not retested) |
| Sleep drain on battery | | (not logged) | 0.71 %/h (323 h) | 0.82 %/h (40 h, incl. 2-hourly wakes) |
| Hot sleep (SoC keeps waking) | | | 10 of 332 sleeps (kernel NVMe cause fixed 12-01, rare cases remain; `wake-timer/` guard) | 0 of 27 |
| Fan | EC loop up to ~3300 rpm (teo) | always ~1330 rpm | always ~1330 rpm | **stops at idle**; starts late under load (SoC ~98 °C), then up to ~2900 rpm |
| Speakers (`speaker-amp/`) | | | amp DSP + tuning work | work; ACPI init table (opt-in) still buzzes; amp "stuck in PS0" auto-recovers |
| `Failed to get value: 6100000` | | 0 | 9 per boot | ~30 per boot (harmless) |
| Camera | | works | works | works |
| NPU (DLA) | | no answer | no answer | no answer (12-28) |

Notes:
- 7.1.0 and the fan/s2idle notes for it are from teo-casares' reports in
  [omarchy discussion #15885](https://github.com/omacom/omarchy/discussions/15885); this machine started on 7.3.0.
- On 8.29.0 one Ubuntu user's built-in keyboard and touchpad did not work (SAM UART timeout,
  [linux-surface#2395](https://github.com/linux-surface/linux-surface/issues/2395)); the cause there was the UART clock,
  not the firmware. Here the keyboard works on all versions.
- No public Linux report about 8.53.1 or SAM 6.68.146 was found (2026-12-28). Nobody reports "don't update".
- The battery and hot-sleep numbers come from `sleep-debug/` logs (sleeps of 1 h or more, battery only).

## History on this machine

### 2026-11-14: 200.0.9.0 (UEFI 8.29.0)
- Applied with the recipe above. This is where it was worked out: the first attempt with Secure Boot off
  failed silently. UEFI 7.3 → 8.29.0 and VBIOS 9A.0B.36.00.04 → 9A.0B.3C.00.01; five capsules applied.
- ACPI: the DSDT power engine plug-in (PEPD) gained new methods (relevant to suspend), SSDT3 changed its
  capability handling, and the audio SSDT (`SsdtAud`) amp init tables were rewritten.
- Linux: boots normally. New harmless kernel messages (`Failed to get value: 6100000`, 9 per boot);
  audio works.

### 2026-12-25: 200.0.12.0 + 200.0.13.0 (UEFI 8.53.1, SAM 6.68.146)
- Applied with the same recipe; Windows Update worked on the first try with Secure Boot on.
- ESRT: four components updated (UEFI, SAM, TCON, touch).
- ACPI: new table `RMEM` (a memory-region list including debug dump areas). The `SsdtAud` tables changed:
  21 writes added to the left amp's init table, and the mic function's table emptied. FACP, FACS, BGRT and
  TPM2 changed only in addresses. The DSDT did not change.
- Linux:
  - Boots normally; `health-check/n1x-check` passes.
  - **The fan now stops at idle** (it used to run at ~1330 rpm). Under load it starts later: in a 40 s CPU
    burn it stayed off until the SoC reached ~98 °C, then ran up to ~2900 rpm. thermal/ did not need to
    throttle.
  - `Failed to get value: 6100000` rose to ~30 per boot; still harmless.
  - The amps' ACPI init table (opt-in `acpi_init=1` in `speaker-amp/`) still makes the speakers buzz with
    the new tables; the default path is unaffected.
  - No sleep problems seen since (the SAM update targets "unexpected restarts").
