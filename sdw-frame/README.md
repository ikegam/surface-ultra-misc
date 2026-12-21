# sdw-frame: speakers, headphones and microphone at the same time

English | [日本語](README_jp.md)

On the Surface Laptop Ultra, ACPI gives SoundWire link 0 a single bus clock (6.144 MHz) and a 48 x 2 frame. One of the
two columns is control, so audio gets 6.144 Mb/s. A 48 kHz 24-bit stereo stream takes 2.304 Mb/s, so only two streams
fit. With speakers, headphones and the built-in microphone in use together (a call with headphones plugged in while
the speakers still play), the third stream fails:

```
soundwire sdw-master-0-0: sdw_compute_bus_params: could not find clock value for bandwidth 6912000
SDW0-PLAYBACK-SimpleJack: ASoC error (-22): at snd_soc_link_prepare() on SDW0-PLAYBACK-SimpleJack
sdw_deprepare_stream: subdevice #0-Playback: inconsistent state state 1
```

The half-prepared stream was still there at the next suspend (the same `inconsistent state` line at suspend entry),
and that sleep cycled out of the SoC's deep state every 0.5 s for an hour (hot in a bag, 15 % battery).

`soundwire-mtk-frame-cols.patch` adds a module option `frame_cols` to `soundwire-mtk` in teo-casares'
`n1x-surface-audio` DKMS package (from [the Gist](https://gist.github.com/teo-casares/8b64949638e1952602a7f435bb34d5b8);
this is a patch to it, the package itself is not copied here). With `frame_cols=4` the frame is 48 x 4 at the same clock
(frame rate 64 kHz instead of 128 kHz), and audio gets 3/4 of the bit rate, 9.216 Mb/s: room for four streams.
Without the option the ACPI frame is used, as before.

Tested on the author's machine (2026-12-20): speakers + headphones + microphone run together, the amps' DSP firmware
starts as before, no bus errors.

## Install

Needs `n1x-surface-audio` from the Gist installed.

```
sudo ./install.sh
```

- patches `/usr/src/n1x-surface-audio-*/mediatek/mtk-sdw-core.c` (once) and rebuilds the DKMS module;
- writes `/etc/modprobe.d/n1x-sdw-frame.conf` (`options soundwire_mtk frame_cols=4`), so every boot uses 48 x 4;
- installs `sdw-reload.sh` as `/usr/local/sbin/n1x-sdw-reload` and runs it with `4`: it unbinds the card, reloads
  `soundwire_mtk` (and the amp driver) with the option and brings the card back, without a reboot. Audio is gone
  for about 25 s. If PipeWire opens the card before both amps are ready, the card comes up with only the "off"
  profile; the script then restarts WirePlumber (and the desktop portals, for screen sharing).

`sudo ./uninstall.sh` removes the option and reloads with the ACPI frame (48 x 2). If the card does not come back
after a reload, reboot.

DKMS rebuilds the patched source for new kernels. Reinstalling `n1x-surface-audio` from the Gist replaces it: run
`install.sh` again.
