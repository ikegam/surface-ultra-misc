# sdw-frame: スピーカー、ヘッドホン、マイクを同時に使う

[English](README.md) | 日本語

Surface Laptop Ultra では、ACPI が SoundWire のリンク 0 に、バスクロック 1 種類(6.144 MHz)と 48 行 x 2 列の
フレームを指定している。2 列のうち 1 列は制御用なので、音声に使えるのは 6.144 Mb/s。48 kHz、24 bit、ステレオの
ストリーム 1 本で 2.304 Mb/s 使うので、同時に流せるのは 2 本まで。スピーカー、ヘッドホン、内蔵マイクを同時に使う
と(スピーカーが鳴ったままヘッドホンを挿して通話するなど)、3 本目が失敗する。

```
soundwire sdw-master-0-0: sdw_compute_bus_params: could not find clock value for bandwidth 6912000
SDW0-PLAYBACK-SimpleJack: ASoC error (-22): at snd_soc_link_prepare() on SDW0-PLAYBACK-SimpleJack
sdw_deprepare_stream: subdevice #0-Playback: inconsistent state state 1
```

準備が中途半端なストリームは次のサスペンドまで残っていた(サスペンドに入るときにも同じ `inconsistent state` が
出た)。そのスリープでは、SoC が深い状態から 0.5 秒ごとに出てくるのが 1 時間続いた(かばんの中で熱くなり、
バッテリーが 15 % 減った)。

`soundwire-mtk-frame-cols.patch` は、teo-casares さんの DKMS パッケージ `n1x-surface-audio`
([Gist](https://gist.github.com/teo-casares/8b64949638e1952602a7f435bb34d5b8) から入れるもの。ここにあるのは
それへのパッチで、パッケージ自体はコピーしていない)の `soundwire-mtk` に、モジュールオプション `frame_cols` を
足す。`frame_cols=4` にすると、同じクロックのままフレームが 48 x 4 になり(フレームレートは 128 kHz から
64 kHz に)、ビットレートの 3/4、9.216 Mb/s を音声に使える。ストリーム 4 本分の余裕がある。オプションを付け
なければ、これまでどおり ACPI のフレームを使う。

作者のマシンで確認済み(2026-12-20):スピーカー、ヘッドホン、マイクが同時に動き、アンプの DSP ファーム
ウェアもこれまでどおり起動し、バスのエラーは出ない。

## インストール

Gist の `n1x-surface-audio` が入っている必要がある。

```
sudo ./install.sh
```

- `/usr/src/n1x-surface-audio-*/mediatek/mtk-sdw-core.c` にパッチを当て(1 回だけ)、DKMS モジュールを作り直す。
- `/etc/modprobe.d/n1x-sdw-frame.conf`(`options soundwire_mtk frame_cols=4`)を書くので、毎回の起動で 48 x 4 に
  なる。
- `sdw-reload.sh` を `/usr/local/sbin/n1x-sdw-reload` として入れ、`4` を付けて実行する。サウンドカードを外し、
  オプションを付けて `soundwire_mtk`(とアンプのドライバ)を読み込み直し、カードを戻す。再起動はいらない。
  音は約 25 秒止まる。両方のアンプの準備ができる前に PipeWire がカードを開くと、カードには「オフ」の設定しか
  なくなる。そのときは、スクリプトが WirePlumber(と、画面共有のためにデスクトップの portal)を再起動する。

`sudo ./uninstall.sh` はオプションを消し、ACPI のフレーム(48 x 2)で読み込み直す。読み込み直したあとカードが
戻らなければ、再起動する。

新しいカーネルでは、DKMS がパッチ済みのソースから作り直す。Gist から `n1x-surface-audio` を入れ直すとパッチは消える
ので、`install.sh` をもう一度実行する。
