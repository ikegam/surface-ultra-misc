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
