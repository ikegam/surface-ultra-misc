# chrome-video: hardware video decode in Chrome

(日本語: [README_jp.md](README_jp.md))

Part of [surface-ultra-misc](../README.md).

Omarchy sets `LIBVA_DRIVER_NAME=nvidia` and ships `libva-nvidia-driver`, and its Chrome flags ask for
`AcceleratedVideoDecodeLinuxGL`, yet Chrome still decodes video on the CPU here: its VA-API wrapper skips any
`nvidia-drm` device (`Should skip nVidia device named: nvidia-drm` in `chrome://gpu`) and leaves the decode list empty.
Add two features to the `--enable-features=` line of `~/.config/chrome-flags.conf` and restart Chrome:

```
VaapiIgnoreDriverChecks,VaapiOnNvidiaGPUs
```

`chrome://gpu` then lists H.264, VP8, VP9, HEVC and AV1 decode, and a YouTube tab drops from ~96 % CPU to ~10 %.

On its own this does not save power: while it decodes, the NVIDIA driver raises the GPU to P0 at 2340 MHz
(YouTube on battery 27.3 W against 21–22 W with CPU decode). [thermal/](../thermal/) caps the GPU at 600 MHz on battery,
which brings it to 20.9 W with smooth playback and leaves the CPU free.

Checked with ffmpeg first: `-hwaccel vaapi` decodes H.264, VP9 and AV1 (AV1 at ~360 fps for 1080p) with
`-threads 1`; ffmpeg's frame-threaded decode stalls with this driver, which Chrome does not use.
