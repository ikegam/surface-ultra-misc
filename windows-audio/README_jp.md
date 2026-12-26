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
2. **D**、その手前の空間オーディオの段(「D」は、このマシンの Windows のオーディオドライバに APO が
   入っている、オーディオの会社のことです)。ここでは、サラウンドデコーダー、スピーカーバーチャライザー
   (「空間の広がり」)、ダイアログ強調を担当しています。
   **作り直さず、あなたの Windows にある D の APO の DLL を、そのまま動かします。** このマシンと同じ ARM64 のコード
   なので、そのまま実行できます。`d/native/peload.c` は小さな PE ローダーで、DLL を配置して
   アドレスを直し、DLL が呼ぶ Windows の機能 183 個を Linux で用意し、TEB/PEB と TLS を作り、x18 を
   TEB 用に守ります。`d_apo.c` が、Windows のオーディオエンジンと同じく APO の COM インター
   フェースで DLL を動かす、PipeWire 用の LADSPA プラグインです。設定には、Windows がスピーカーのために
   レジストリに書いた値(D の Windows アプリで最後に選んだプロファイル)を渡します。ライセンスや機器の確認を
   回避するようなことはしていません(DSP の DLL には確認自体がなく、設定値はあなたのマシンの本物です)。

2つの処理を入れると、高音は Windows の録音とほぼ同じになり、Windows の空間の広がりも戻ります。

```
アプリ -> 「Speakers (Windows + D)」 -> D の DLL(peload)-> Surface APO -> アンプ(DSP)-> スピーカー
アプリ -> 「Speakers (Windows, no D)」 -------------------------> Surface APO -> アンプ(DSP)-> スピーカー
```

このリポジトリには、Windows のものは何も入っていません。`install.sh` が、あなたの Windows のパーティション
から読み込みます。読み込むのは `SurfaceAPO_*.json`、`SurfaceAPO.dll`(Crystal のバンドパスフィルターの
係数を、DLL 自身の設計処理をエミュレートして計算するためだけ)、D の APO の DLL、D のレジストリの
値です。パーティションがマウントされていなければ、変換のあいだだけ読み取り専用でマウントして、終わったら
外します。

## インストール

`speaker-amp/`(アンプの DSP)、Windows のパーティション、`gcc`、`uv` が必要です。2つの処理は1つの
PipeWire のプロセスで動きます。再生中に1コアの約 7%、メモリ約 40 MB、ディスク約 3 MB です。

```
./install.sh                  # または ./install.sh /Windows/の/マウント先
# 任意:Omarchy の音声メニューを整理する(処理があるあいだ、処理なしのスピーカーを隠す)
sudo mkdir -p /usr/share/omarchy-platform
sudo install -m644 omarchy/audio.json /usr/share/omarchy-platform/audio.json
```

普段は **Speakers (Windows + D)** を選んでください。**Speakers (Windows, no D)** は、D の立体感
なしの素直な音で、遅延も短い(D の 16 ms がない)ので、通話に向いています。D のプロファイルは
`d-profile` で切り替えられます(下を参照)。

## D のプロファイル

D の Windows アプリのプロファイルは全部使えます:`dynamic`(ダイナミック)、`movie`(映画)、`music`(音楽)、
`game`(ゲーム)、`voice`(音声)、`voice_onlinecourse`(オンライン授業)。`install.sh` が、あなたの
チューニング XML からプロファイルごとの設定(D の設定サービスが書くのと同じ値)を作り、Windows で
最後に使っていたプロファイルで始めます。

```
d-profile              # 一覧(* が今のもの)
d-profile music        # 切り替え
d-profile next         # 順番に切り替え(キーに割り当てると便利)
```

切り替えは、再生を止めずにその場で効きます(音も途切れません)。裏で新しい D の APO を用意して、
次の音の区切りで差し替えています。選んだプロファイルは `~/.config/surface-apo/d-profile` に残ります。

## 音量

音量キーは、いつもどおり使えます。`surface-apo-volume` が音量をプラグインに渡して、Windows と同じく
**D のあと、Surface の処理の入口**でかけます。音量に応じた EQ やコンプレッサーの段階も、この値で
選びます。`~/.config/surface-apo/offset_db`(既定 12)で余裕を足します。スライダーの約 70% から上は、
コンプレッサーとリミッターが割れないように抑えます。ハードウェア側の
出力先は 100% に固定します。

## 中身

| パス | 内容 |
|---|---|
| `surface-apo/surface_apo.c` | LADSPA プラグイン:Surface APO の処理 |
| `surface-apo/surface_apo_tuning.py` | あなたの `SurfaceAPO_*.json` と `SurfaceAPO.dll` → 設定ファイル |
| `surface-apo/offline-host.py` | プラグインで WAV を処理する(テスト用) |
| `d/native/peload.c` | 最小限の ARM64 PE ローダー:DLL をそのまま実行する |
| `d/native/d_apo.c` | D の DLL を APO の COM インターフェースで動かす LADSPA プラグイン(`-DD_APO_TEST` で標準入出力のテストツール) |
| `d/d_props.py` | `SYSTEM` レジストリハイブから、D の設定値を取り出す |
| `bin/surface-apo-volume` | 音量の受け渡し。サウンドカードが作り直されたとき(アンプの電源の入れ直し、復帰)に処理も作り直す |
| `pipewire/`、`systemd/` | 2つの出力先と、ユーザーサービス(`surface-apo`、`surface-apo-volume`) |

`uninstall.sh` で、サービスと設定を消せます。

## 来歴

ほかの機種で同じことをする人のために、どう進めたかを残しておきます。

1. USB マイクで同じ曲を Windows と Linux で録って比べ、差(低音と高音)を見つけた。
2. ドライバの中に Surface APO の設定を見つけ、`SurfaceAPO.dll` を解析して、処理を LADSPA プラグインとして
   作り直した。
3. **本物の D の DLL は、まず Wine の上で動かした**(自分でビルドした aarch64 版 Wine と、APO の
   COM インターフェースで DLL を動かす小さなホストプログラム)。これで、DLL が Windows の外でも
   レジストリの設定値で動くこと、Windows の「広がり」が出ることを、1日のうちに確かめられた。ここまで
   短期間で実現できたのは、Wine のおかげです。
4. 省リソースのために、Wine を peload に置き換えた。Wine はディスク約 2.4 GB、別プロセスとパイプ、
   メモリ約 200 MB、1コアの約 17% を使っていたのに対して、peload はディスク約 3 MB、PipeWire の中で
   動き、メモリ約 40 MB、約 7% です。Wine で動かした結果を基準にして、peload の出力がビット単位で同じ
   ことを確かめた。

## 制限

- 遅延:D が報告する 16 ms。
- peload は、この DLL が使う機能だけを用意しています。DLL の中で C++ の例外が起きた場合は扱えず、
  メッセージを出して止まります。
- Windows の更新で `SurfaceAPO.dll` が変わると、Crystal の設計処理の場所がずれることがあります。その場合
  `surface_apo_tuning.py` は、推測で続けずに止まります。
