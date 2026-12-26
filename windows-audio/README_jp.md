# windows-audio:Windows のスピーカーの音を Linux で

(English: [README.md](README.md))

**このリポジトリでいちばん大きな改善です。** Surface Laptop Ultra のスピーカーは、Linux だと Windows より
薄く、こもった音でした。USB マイクで同じ曲を録って比べると、Linux は **100〜300 Hz が約 15〜19 dB、5 kHz
以上が約 20 dB 足りません**でした。アンプの DSP は原因ではありません(`speaker-amp/` が Windows と同じ
ファームと音作りを読み込んでいます)。足りなかったのは、Windows がアンプの手前で動かしている、2つの
ソフトウェアの処理です。

1. **Surface APO**(Microsoft の EFX 段)。メインの EQ、音量に応じた補正(音量を下げるほど低音と高音を
   持ち上げる)、8帯域のコンプレッサー、「Crystal」という帯域ごとのリミッター、先読みのリミッターで
   できています。設定は、Windows のドライバの中の JSON(`SurfaceAPO_308E.json`)です。
   ここでは LADSPA プラグインとして**作り直しました**(`surface-apo/surface_apo.c`)。処理の順番、帯域の
   分け方、検出のしかた、アタック/ホールド/リリース、音量による段階の選び方、それに Windows が使う近似
   計算まで、プログラムを解析して再現しています。数値は、インストールのときに、あなたの Windows から
   読み込みます。
2. **D(D3)**、その手前の段。ここでは、サラウンドデコーダー、スピーカーバーチャライザー
   (「空間の広がり」)、ダイアログ強調を担当しています。
   **作り直さず、あなたの `DAPOVR.dll` をそのまま動かします**(aarch64 版の Wine の上で)。小さな
   ホスト(`d/dhost.c`)が、Windows のオーディオエンジンと同じく APO の COM インターフェースで
   読み込みます。設定には、Windows がスピーカーのためにレジストリに書いた値(D Access で最後に
   選んだプロファイル)を渡します。ライセンスや機器の確認を回避するようなことはしていません(DSP の
   DLL には確認自体がなく、設定値はあなたのマシンの本物です)。

2つの処理を入れると、高音は Windows の録音とほぼ同じになり、Windows の空間の広がりも戻ります。

```
アプリ -> 「Speakers (Windows + D)」 -> DAPOVR.dll(Wine)-> Surface APO -> アンプ(DSP)-> スピーカー
アプリ -> 「Speakers (Windows, no D)」 ----------------------> Surface APO -> アンプ(DSP)-> スピーカー
```

このリポジトリには、Windows のものは何も入っていません。`install.sh` が、あなたの Windows のパーティション
から読み込みます。読み込むのは `SurfaceAPO_*.json`、`SurfaceAPO.dll`(Crystal のバンドパスフィルターの
係数を、DLL 自身の設計処理をエミュレートして計算するためだけ)、`DAPOVR.dll`、D のレジストリの
値です。パーティションがマウントされていなければ、変換のあいだだけ読み取り専用でマウントして、終わったら
外します。

## インストール

`speaker-amp/`(アンプの DSP)と Windows のパーティションが必要です。Wine のビルドに `clang`、`lld`、
`flex`、`bison` が必要で、時間がかかり、約 1.3 GB 使います。

```
sudo pacman -S lld            # なければ
./install.sh                  # または ./install.sh /Windows/の/マウント先
# 任意:Omarchy の音声メニューを整理する(内部の部品と、処理なしのスピーカーを隠す)
sudo mkdir -p /usr/share/omarchy-platform
sudo install -m644 omarchy/audio.json /usr/share/omarchy-platform/audio.json
```

普段は **Speakers (Windows + D)** を選んでください。**Speakers (Windows, no D)** は、D の立体感
なしの素直な音で、遅延も約 20〜30 ms 短いので、通話に向いています。Windows で D のプロファイルを
変えたら、もう一度 `install.sh` を実行すると反映されます。

## 音量

音量キーは、いつもどおり使えます。`surface-apo-volume` が音量をプラグインに渡して、Windows と同じく
**D のあと、Surface の処理の入口**でかけます。音量に応じた EQ やコンプレッサーの段階も、この値で
選びます。`~/.config/surface-apo/offset_db`(既定 18)で余裕を足します。スライダー 50% で処理を目いっぱい
使った大きさになり、それより上はコンプレッサーとリミッターが割れないように抑えます。ハードウェア側の
出力先は 100% に固定します。

## 中身

| パス | 内容 |
|---|---|
| `surface-apo/surface_apo.c` | LADSPA プラグイン:Surface APO の処理 |
| `surface-apo/surface_apo_tuning.py` | あなたの `SurfaceAPO_*.json` と `SurfaceAPO.dll` → 設定ファイル |
| `surface-apo/offline-host.py` | プラグインで WAV を処理する(テスト用) |
| `d/dhost.c`、`audioeng.*` | `DAPOVR.dll` を動かす Wine 用ホスト。`audioeng.dll` の2つの関数の代わり |
| `d/d_props.py` | `SYSTEM` レジストリハイブから、D の設定値を取り出す |
| `d/build-wine.sh` | 最小構成の aarch64 版 Wine のビルド |
| `bin/d-real` | `pw-record` → dhost → `pw-play` のつなぎ |
| `bin/surface-apo-volume` | 音量の受け渡し。サウンドカードが作り直されたとき(アンプの電源の入れ直し、復帰)に処理も作り直す |
| `pipewire/`、`systemd/` | 2つの出力先と、ユーザーサービス(`surface-apo`、`surface-apo-volume`、`d-real`) |

`uninstall.sh` で、サービスと設定を消せます(Wine と設定ファイルは、消すまで `~/.local` に残ります)。

## 制限

- 使う D のプロファイルは、Windows で最後に書かれたものだけです。Linux 側での切り替えは、まだです。
- 遅延:D が報告する 16 ms と、受け渡しの分。
- Windows の更新で `SurfaceAPO.dll` が変わると、Crystal の設計処理の場所がずれることがあります。その場合
  `surface_apo_tuning.py` は、推測で続けずに止まります。
