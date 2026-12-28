# chrome-video: Chrome でハードウェア動画デコード

(English: [README.md](README.md))

[surface-ultra-misc](../README_jp.md) の一部です。

Omarchy は `LIBVA_DRIVER_NAME=nvidia` を設定し、`libva-nvidia-driver` も入れ、Chrome のフラグでも
`AcceleratedVideoDecodeLinuxGL` を指定しています。それでもこの機械の Chrome は動画を CPU でデコードしていました。
Chrome の VA-API 処理が `nvidia-drm` のデバイスを飛ばすためです(`chrome://gpu` に `Should skip nVidia device named:
nvidia-drm` と出て、デコードの一覧が空)。`~/.config/chrome-flags.conf` の `--enable-features=` の行に次の 2 つを足し、
Chrome を再起動します:

```
VaapiIgnoreDriverChecks,VaapiOnNvidiaGPUs
```

すると `chrome://gpu` に H.264・VP8・VP9・HEVC・AV1 のデコードが並び、YouTube のタブの CPU 使用率は約 96 % から約 10 % に
下がります。

これだけでは電力は下がりません。デコード中、NVIDIA のドライバが GPU を P0・2340 MHz まで上げるためです(バッテリーで
YouTube 27.3 W、CPU デコードなら 21〜22 W)。[thermal/](../thermal/) がバッテリー時に GPU を 600 MHz に制限するので、
20.9 W になり、再生は滑らかなまま CPU も空きます。

先に ffmpeg で確認しました: `-hwaccel vaapi` で H.264・VP9・AV1 をデコードできます(1080p の AV1 で約 360 fps)。ただし
`-threads 1` のときです。ffmpeg のフレームスレッドのデコードはこのドライバで止まりますが、Chrome はそれを使いません。
