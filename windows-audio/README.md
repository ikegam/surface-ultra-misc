# windows-audio: the Windows speaker sound on Linux

(日本語: [README_jp.md](README_jp.md))

**This is the biggest single improvement in this repository.** On Linux the Surface Laptop Ultra speakers
sounded thin and boxy next to Windows. Measured with a USB microphone against the same song, Linux was
about **15–19 dB short at 100–300 Hz and about 20 dB short above 5 kHz**. The amplifier DSP was not the
cause (`speaker-amp/` already loads the same firmware and tuning as Windows). Two software stages that
Windows runs before the amplifiers were missing:

1. **Surface APO** (Microsoft's EFX stage). It runs a main EQ, volume-dependent shelves (more bass and
   treble at low volume), an 8-band DRC, the "Crystal" band limiters and a lookahead limiter. Its tuning
   is a JSON file in the Windows driver store (`SurfaceAPO_308E.json`).
   **Re-implemented** here as a LADSPA plugin (`surface-apo/surface_apo.c`). Block order, crossover tree,
   detector, attack/hold/release, volume-set selection and even Windows' fast-math approximations were
   reproduced from the binary. The numbers are read from your own Windows install at install time.
2. **D (D3)**, the stage before it. Here it does the surround decoding, the speaker
   virtualizer (the "space") and dialog enhancement.
   **Not re-implemented: your own `DAPOVR.dll` runs as is**, under an aarch64 Wine build. A small host
   (`d/dhost.c`) loads it the same way Windows' audio engine does, through the APO COM interfaces,
   and hands it the parameters Windows wrote to the registry for the speaker endpoint (the profile last
   chosen in D Access). No licence or device check is bypassed: the DSP DLL has none, and the
   parameters are the genuine ones from your machine.

After both stages the treble matches the Windows recording, and the spaciousness of Windows is back.

```
app -> "Speakers (Windows + D)" -> DAPOVR.dll (Wine) -> Surface APO chain -> amps (DSP) -> speakers
app -> "Speakers (Windows, no D)" ----------------------> Surface APO chain -> amps (DSP) -> speakers
```

Nothing from Windows is stored in this repository. `install.sh` reads it from your Windows partition:
`SurfaceAPO_*.json`, `SurfaceAPO.dll` (only to compute the Crystal band-pass filters by running its own
design function under emulation), `DAPOVR.dll`, and the D registry values. If the partition is not
mounted, `install.sh` mounts it read-only for the conversion and unmounts it again.

## Install

Needs `speaker-amp/` (amp DSP) and the Windows partition. Building Wine needs `clang`, `lld`, `flex` and
`bison`; it takes a while and about 1.3 GB.

```
sudo pacman -S lld            # if missing
./install.sh                  # or ./install.sh /path/to/windows/mount
# optional, tidies the Omarchy audio menu (hides the internal tap and the bare speaker):
sudo mkdir -p /usr/share/omarchy-platform
sudo install -m644 omarchy/audio.json /usr/share/omarchy-platform/audio.json
```

Pick **Speakers (Windows + D)** for everyday use. **Speakers (Windows, no D)** gives a plainer
sound with about 20–30 ms less latency, which helps for calls. If you change the D profile on Windows,
run `install.sh` again to pick it up.

## Volume

The volume keys work as usual. `surface-apo-volume` hands the volume to the plugin. As on Windows, the gain
is applied at the start of the Surface stage, after D, and the volume picks the volume-dependent EQ/DRC
set. `~/.config/surface-apo/offset_db` (default 18) adds headroom: at the 50 % slider position you get the
level of the full-scale chain, and above that the DRC and limiter hold the peaks. The hardware sink stays at
100 %.

## Pieces

| Path | What |
|---|---|
| `surface-apo/surface_apo.c` | LADSPA plugin: the Surface APO chain |
| `surface-apo/surface_apo_tuning.py` | your `SurfaceAPO_*.json` + `SurfaceAPO.dll` → tuning file |
| `surface-apo/offline-host.py` | run the plugin over a WAV (testing) |
| `d/dhost.c`, `audioeng.*` | Wine host for `DAPOVR.dll`; stub for the two `audioeng.dll` exports it imports |
| `d/d_props.py` | D endpoint parameters from your `SYSTEM` registry hive |
| `d/build-wine.sh` | minimal aarch64 Wine build |
| `bin/d-real` | `pw-record` → dhost → `pw-play` pipeline |
| `bin/surface-apo-volume` | volume follower; re-creates the chain after the card is rebuilt (amp power cycle, resume) |
| `pipewire/`, `systemd/` | the two sinks, user services (`surface-apo`, `surface-apo-volume`, `d-real`) |

`uninstall.sh` removes the services and configs (Wine and the tuning stay in `~/.local` until you delete
them).

## Limits

- Only the D profile last written on Windows is used. Switching profiles on Linux is not done yet.
- Latency: D reports 16 ms, plus the pipe hops.
- If a Windows update changes `SurfaceAPO.dll`, the Crystal design function may move;
  `surface_apo_tuning.py` refuses to run in that case instead of guessing.
