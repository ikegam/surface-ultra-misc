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
2. **D**, the spatial-audio stage before it ("D" is the audio vendor whose APO ships with this
   machine's Windows audio driver). Here it does the surround decoding, the speaker
   virtualizer (the "space") and dialog enhancement.
   **Not re-implemented: your own copy of D's APO DLL runs as is.** It is ARM64 code like this machine, so
   it runs natively: `d/native/peload.c` is a small PE loader (maps and relocates the DLL, gives its
   183 Windows imports Linux implementations, provides a TEB/PEB and TLS, keeps x18 for the TEB), and
   `d_apo.c` drives the DLL like the Windows audio engine does, through the APO COM interfaces, as a
   LADSPA plugin inside PipeWire. It gets the parameters Windows wrote to the registry for the speaker
   endpoint (the profile last chosen in D's Windows app). No licence or device check is bypassed: the DSP DLL
   has none, and the parameters are the genuine ones from your machine.

After both stages the treble matches the Windows recording, and the spaciousness of Windows is back.

```
app -> "Speakers (Windows + D)" -> D's DLL (peload) -> Surface APO chain -> amps (DSP) -> speakers
app -> "Speakers (Windows, no D)" -------------------------> Surface APO chain -> amps (DSP) -> speakers
```

Nothing from Windows is stored in this repository. `install.sh` reads it from your Windows partition:
`SurfaceAPO_*.json`, `SurfaceAPO.dll` (only to compute the Crystal band-pass filters by running its own
design function under emulation), D's APO DLL, and D's registry values. If the partition is not
mounted, `install.sh` mounts it read-only for the conversion and unmounts it again.

## Install

Needs `speaker-amp/` (amp DSP), the Windows partition, `gcc` and `uv`. Both stages run in one PipeWire
filter-chain process: about 7 % of one core while playing, about 40 MB of memory, about 3 MB on disk.

```
./install.sh                  # or ./install.sh /path/to/windows/mount
# optional, tidies the Omarchy audio menu (hides the bare speaker while the chain runs):
sudo mkdir -p /usr/share/omarchy-platform
sudo install -m644 omarchy/audio.json /usr/share/omarchy-platform/audio.json
```

Pick **Speakers (Windows + D)** for everyday use. **Speakers (Windows, no D)** gives a plainer
sound with less latency (D reports 16 ms), which helps for calls. Switch the D profile with `d-profile`
(below).

## D profiles

The profiles of D's Windows app are all there: `dynamic`, `movie`, `music`, `game`, `voice`, `voice_onlinecourse`.
`install.sh` builds one parameter set per profile from your tuning XML (the values D's settings service
would write) and starts with the profile Windows used last.

```
d-profile              # list, * = current
d-profile music        # switch
d-profile next         # cycle, e.g. on a key binding
```

The switch is live and gap-free: a new instance of the D APO is set up on a worker thread and swapped in
between two audio periods. The choice is kept in `~/.config/surface-apo/d-profile`.

## Volume

The volume keys work as usual. `surface-apo-volume` hands the volume to the plugin. As on Windows, the gain
is applied at the start of the Surface stage, after D, and the volume picks the volume-dependent EQ/DRC
set. `~/.config/surface-apo/offset_db` (default 12) adds headroom above the plain chain level: from about
70 % of the slider up, the DRC and limiter hold the peaks. The hardware sink stays at
100 %.

## Pieces

| Path | What |
|---|---|
| `surface-apo/surface_apo.c` | LADSPA plugin: the Surface APO chain |
| `surface-apo/surface_apo_tuning.py` | your `SurfaceAPO_*.json` + `SurfaceAPO.dll` → tuning file |
| `surface-apo/offline-host.py` | run the plugin over a WAV (testing) |
| `d/native/peload.c` | minimal ARM64 PE loader: runs the DLL natively |
| `d/native/d_apo.c` | LADSPA plugin that drives D's DLL through the APO COM interfaces (`-DD_APO_TEST`: stdin/stdout test tool) |
| `d/d_props.py` | D endpoint parameters from your `SYSTEM` registry hive |
| `bin/surface-apo-volume` | volume follower; re-creates the chain after the card is rebuilt (amp power cycle, resume) |
| `pipewire/`, `systemd/` | the two sinks, user services (`surface-apo`, `surface-apo-volume`) |

`uninstall.sh` removes the services and configs.

## History

How this came together, for anyone doing the same on another machine:

1. Measured Windows and Linux with a USB microphone on the same song and found the gap (bass and treble).
2. Found the Surface APO tuning in the driver store, reverse-engineered `SurfaceAPO.dll`, and re-implemented
   the chain as the LADSPA plugin.
3. **Ran the real D DLL under Wine first** (a self-built aarch64 Wine and a small host program
   that drove the APO through its COM interfaces). That proved within a day that the DLL can run outside
   Windows with the registry parameters and gives the Windows "space"; it is the reason this got done so
   fast.
4. Replaced Wine with peload to save resources: Wine needed about 2.4 GB on disk, a separate process with
   pipes, ~200 MB of memory and ~17 % of a core; peload needs ~3 MB, runs in the PipeWire graph, ~40 MB and
   ~7 %. The Wine run served as the reference: peload's output is bit-identical to it.

## Limits

- Latency: D reports 16 ms.
- peload implements what this DLL uses; C++ exceptions inside the DLL are not supported (it aborts with a
  message instead).
- If a Windows update changes `SurfaceAPO.dll`, the Crystal design function may move;
  `surface_apo_tuning.py` refuses to run in that case instead of guessing.
