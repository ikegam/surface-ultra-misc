# speaker-tuning: bass enhancer and limiter as a PipeWire filter

(日本語: [README_jp.md](README_jp.md))

Part of [surface-ultra-misc](../README.md).

Optional, on top of `speaker-amp`. The amps' DSP (speaker-amp) does the speaker correction, left and right
separately; what it leaves out is body. This adds a bass enhancer (Calf) and a brickwall limiter (LSP) in front of
the built-in speakers, as a PipeWire filter-chain (`surface-ultra-speaker.conf`). It is a WirePlumber smart filter:
everything that plays on the speakers passes through it, the speakers stay the default output, and headphones are
not affected.

```
cd speaker-tuning
./install.sh                # needs: sudo pacman -S lsp-plugins-lv2 calf
./install.sh --no-restart   # takes effect at the next login
./uninstall.sh
./spfilter off|on|toggle    # compare with the bare speakers, no PipeWire restart
```

The PipeWire restart is followed by a restart of the desktop portals, otherwise screen sharing breaks.

**Where the graph comes from.** The Windows Dolby driver has a tuning for this machine
(`SOUNDWIRE_SDCAFUNCTION_10_MAN_025D_FUNC_1320_SUBSYS_308E10EC.xml`). Earlier versions of `install.sh` read it from
the Windows partition and converted it with
[speaker-tuning-to-easyeffects](https://github.com/antoinecellerier/speaker-tuning-to-easyeffects) (MIT). The tuning
has the speaker EQ (`audio-optimizer`), the graphic EQ and the bass enhancer off and neutral regulator thresholds,
so the converted impulse response was flat (within 0.4 dB below 4 kHz, -1.4 dB at 12 kHz, the same for both
channels) and the only parts that did anything were the converter's bass enhancer and limiter. This directory now
ships that graph without the convolver; nothing from Windows is needed. By ear it is the same (compared 2026-12-04).
`install.sh` removes the files of the earlier version (`Dolby_*.conf`, `Dolby_*.irs`, the cached XML).

Changes from the converted graph: no +4 dB boost (`volmax`) into the limiter and no automatic level regulation
(ALR), which pulled everything, vocals included, up and down with the mix (speaker-amp's amp gain of 85 makes up
for the boost in the analog domain); the limiter is a plain brickwall at -1 dBFS; the bass enhancer runs at 2
instead of 3.98. Windows has the bass enhancer off, but without it this chassis loses its body.

**Voicing tried and not kept** (2026-12-04, candidates switched live by ear). An EQ between the bass enhancer and
the limiter (low shelf +4 dB at 120 Hz, +2.5 dB around 3 kHz, high shelf +6 dB at 8 kHz) was the pick of the set,
but the plain graph stayed the default: voicing these speakers well needs measurement and ears on the hardware.
If someone publishes a better tuning for this machine, that is what should go here.

**What the bass enhancer does** (measured on the filter's output, 60 Hz at 0.25 + 1 kHz at 0.1 in): 60 Hz comes
out at 0.89, the limiter's ceiling, with a third harmonic of 0.05. So it is mostly a strong bass lift (about
+11 dB) held by the limiter, not harmonics. [bankstown](https://github.com/chadmed/bankstown) (Asahi Linux's
psychoacoustic bass plugin) with the MacBook Air values does the opposite, keeping or cutting the fundamental and
adding small harmonics (60 Hz out at 0.18-0.25, third harmonic 0.01 or less); it was not adopted. Stereo widening in front of the filter (side signal
+4..+12 dB, one-stage crosstalk cancellation, 0.6 ms inter-channel delay, all-pass decorrelation) made little
difference on these speakers.

**Playback starting late.** When the speakers have been idle, PipeWire closes them and the amps power down; waking
the link, both amps and their DSP takes about 2 s, so the first sound comes late. This is the default and is left
that way here: speaker-amp checks both DSPs at every playback start, and letting the speakers suspend saves ~0.8 W
at idle. If the delay bothers you, `./no-suspend.sh on` keeps the speakers open (a WirePlumber rule,
`wireplumber/51-speaker-no-suspend.conf`); `./no-suspend.sh off` undoes it.
