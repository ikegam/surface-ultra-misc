# power-notes: battery measurements and open leads

(日本語: [README_jp.md](README_jp.md))

Part of [surface-ultra-misc](../README.md). Notes, not an installer: what was measured on battery and what is still
open. Kernel 7.3.8-26-omarchy, UEFI 8.53.1 / SAM 6.68.146, NVIDIA 620.85.02 (PR #5579 build), 2026-12-28.

## Where the power goes (battery, measured with `BAT1/power_now`)

| State | Power |
|---|---|
| Normal use (browser, terminals) | 17–20 W (90.4 Wh pack → ~5 h) |
| Zoom in Chrome with the camera | ~23 W |
| YouTube, CPU decode (before) | 21–22 W |
| YouTube, GPU decode, no cap | 27.3 W |
| YouTube, GPU decode, GPU capped at 600 MHz | 20.9 W |
| Backlight 100 % / 52 % / 0 %, hands off | 23.9 / 17.5–17.9 / 16.6 W |

- At the usual 52 % the backlight costs ~1 W; 100 % adds ~6 W.
- With the backlight off 16.6 W remain: the SoC (`\_TZ.PSOC`) ~8 W, the rest outside it (LPDDR, panel timing
  controller at 3270x2180, always-on controllers, NVMe, Wi-Fi).
- Software is not the problem: the CPUs reach the deepest runtime idle state they are allowed, and a clean trace
  shows ~800 function-call IPIs/s with nothing abnormal.

## What changed for battery (2026-12-28)

- [thermal/](../thermal/): GPU capped at 600 MHz on battery. Chrome's hardware decode otherwise pulls the GPU to P0
  at 2340 MHz. 300 MHz saves nothing more: P0 costs a fixed 3–4 W whatever the clock.
- [display-power/](../display-power/): 60 Hz + VRR on battery (panel EDID: adaptive sync 24–120 Hz), ~0.4 W.
- [chrome-video/](../chrome-video/): Chrome skips VA-API on `nvidia-drm`; `VaapiIgnoreDriverChecks,VaapiOnNvidiaGPUs`
  turn on H.264 / VP8 / VP9 / HEVC / AV1 decode.
- [wifi-powersave/](../wifi-powersave/): Omarchy's own rule turns Wi-Fi power save off on battery for radios it has
  not verified (the MT7925 among them); ours now runs after it.

## Findings worth sharing

- SoC power limits on this Surface (MediaTek SPBM block `\_SB.MTEL`, `0x1C238000`, offsets from
  NVIDIA/open-gpu-kernel-modules#1521): PL1 80 W, PL2 95 W, GPU budget 88 W, identical on AC and battery; the OS
  fields are unset. Unlike the Lenovo there (25 W), nothing is throttled here.
- CPU idle states LPI-5 and LPI-6 report a target residency of 0xFFFFFFFF µs, so they are for s2idle only; LPI-4 is
  the deepest state at runtime. Not a bug.
- The ACPI PEP table (`\_SB.PEPD` `_DSM`, 76 devices) lists the four xHCI controllers (USB0/1/2/5) and the USB4
  hosts (UBF0–2) for D3 when idle. On Linux their root hubs and routers suspend, but the controllers themselves
  report runtime PM "unsupported" and stay on. Omarchy's patched `mtk_pwrap` already parses this table and maps each
  device to an SSPM SCMI device id (USB0–5 = 0x0–0x5, UBF0–3 = 0x6–0x9).
- NPU (DLA): on UEFI 8.53.1 the DLA HFRP channel is still not started by firmware (same as 8.29).

## Open leads

1. Power the idle xHCI / USB4 controllers off through SSPM SCMI, the way the PEP table asks (expected 1–2 W).
2. Keep the GPU out of P0 during video decode on battery (PowerMizer registry keys; needs a driver reload).
3. Report the Wi-Fi power save override to Omarchy.
