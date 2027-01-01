# surface-ultra-misc

(English: [README.md](README.md))

Microsoft Surface Laptop Ultra(NVIDIA N1X SoC、arm64)を Linux で使うための小物集です。
カメラは別リポジトリ [surface-ultra-camera](https://github.com/ikegam/surface-ultra-camera) にあります。

非公式のもので、Microsoft・NVIDIA・MediaTek とは関係ありません。Omarchy(linux-omarchy 7.3-3 と 7.3.6-20。[カーネルの更新](#カーネルの更新)を参照)で確認しています。

## ファームウェア(UEFI)を更新する前に

**Surface のファームウェア更新は元に戻せません。先に [`firmware/`](firmware/README_jp.md) を読んでください。**
UEFI のバージョンごとに Linux でどう動いたかの表と、デュアルブート環境での更新のしかた(Windows がカプセルを
当てる間は Secure Boot をオンにする必要があります)をまとめています。2026-12-29 時点の要点:

- **8.53.1 + SAM 6.68.146(最新):おすすめ。** Linux は起動し、最初の 27 回のスリープで失敗なし。アイドル時はファンが止まります。
  「更新するな」という公開の報告はありません。
- 8.29.0:動きますが、約 10 時間を超えるスリープから戻りませんでした(`wake-timer/` で回避)。
- 7.3.0:バッテリーで蓋を閉じたスリープが 4 回中 4 回落ちました。
- どのバージョンでも:起動は GRUB 経由(7.1.0 と 8.29.0 では Limine だとリセットされる)。NPU はまだ応答しません。

## 目玉:Windows のスピーカーの音

**[`windows-audio/`](windows-audio/) が、このリポジトリでいちばん大きなものです。** Windows のスピーカーの音を Linux で
再現します。Microsoft の Surface APO の処理(EQ、音量に応じた補正、8帯域のコンプレッサー、帯域ごとのリミッター)を
作り直したものと、あなたの Windows にある D(空間オーディオ)の DLL を、小さな PE ローダーでそのまま動かすもの(サラウンドとスピーカーバーチャライザー)
の組み合わせです。以前の Linux は、低音が約 15〜19 dB、高音が約 20 dB 足りませんでしたが、今は Windows の録音と
ほぼ同じです。必要なものは、インストールのときに、あなたの Windows のパーティションから読み込みます。

## クレジット

teo-casares さんによる、この機種で Omarchy を動かす取り組みの上に成り立っています。
[Gist](https://gist.github.com/teo-casares/8b64949638e1952602a7f435bb34d5b8)(カーネルパッチ、DKMS モジュール、
サービス)と [omacom/omarchy discussion #15885](https://github.com/omacom/omarchy/discussions/15885) を先に見てください。
以下はその環境を前提にしています。

| ディレクトリ | 内容 | teo-casares さんの成果との関係 |
|---|---|---|
| [`als/`](als/) | 照度センサーのドライバ | 独立 |
| [`thermal/`](thermal/) | SoC 電力・表面温度の制御(CPU と GPU の制限、2 つのプロファイル)、Tj の安全網 | 独立。teo さんのファン制御デーモンを補うもので、`ssam-helper` が登録する SSAM 温度センサーを読む |
| [`ssam-helper/`](ssam-helper/) | 標準 SSAM + 補助モジュール | **teo さんが discussion で示した方式**を独自に実装したもの |
| [`backlight/`](backlight/) | 自動輝度 | NVIDIA ドライバの明るさ調整を使う独立したサービス(Omarchy 4.6.0rc2 以降)。以前の構成向けには、**teo さんの `n1x-edp-backlight` へのパッチ**(スクリプト本体はここには入れていない) |
| [`power-button/`](power-button/) | 電源ボタンのドライバ | 独立したドライバ。phantom の「音量下げ」(浮いた `MSHW0040` のピン)の原因は teo さんが見つけたもの |
| [`suspend/`](suspend/) | ふたを閉じたときの誤復帰の防止、復帰直後にキーが効かない問題 | ふた閉じのフックは **teo さんが discussion で示した方式**を独自に実装し、タッチパッドと電源ボタンを足したもの。NVIDIA の部分は独立 |
| [`sapd-lps0/`](sapd-lps0/) | サスペンド前後に Surface 固有の Modern Standby 通知を送る(試験中。長いスリープのリセットは止まらなかった。`wake-timer/` 参照) | 独立 |
| [`osi-idle/`](osi-idle/) | Windows と同じ PSCI OS-initiated モードで CPU アイドルと s2idle を動かす(試験中。長いスリープのリセットは止まらなかった。`wake-timer/` 参照) | 独立 |
| [`sleep-debug/`](sleep-debug/) | サスペンドの診断:最後の PM 段階を UEFI 変数に残す、起動時のレポート、サスペンドごとのログ | 独立 |
| [`wake-timer/`](wake-timer/) | s2idle 中に 2 時間ごとに起こし、10 時間以上のスリープでリセットされないようにする(19.3 時間のスリープを 1 回越えた) | amurgola さんの `n1x_wake_timer`、DMI 判定だけ変更 |
| [`nvme-s2idle/`](nvme-s2idle/) | サスペンドで SSD を止める。止めないと、Linux 7.3.6 以降は毎回スリープ中に約 13 W 使う | 独立(起動時の指定と、Omarchy のカーネルに提案中のパッチ) |
| [`keyboard/`](keyboard/) | Caps Lock の遅れ、キー再マップでの連打、バックライト(放置で消灯、復帰・蓋を開けたあとに消えたままになる問題の対処) | 独立 |
| [`wifi-powersave/`](wifi-powersave/) | バッテリー時だけ Wi-Fi の省電力 | 独立 |
| [`display-power/`](display-power/) | 内蔵パネルをバッテリー時は 60 Hz + VRR、AC では 120 Hz に。Windows の Surface カラープロファイルと 10 bit 出力 | 独立 |
| [`usb-c/`](usb-c/) | USB-C ポート、PD、充電器の情報(EC 経由の UCSI) | Force67 さんの NixOS モジュールのドライバ(GPL-2.0)をそのまま使用 |
| [`touchpad/`](touchpad/) | タッチパッドの振動の強さとクリックの力 | 独立(設定を最初に見つけたのは Force67 さん) |
| [`chrome-video/`](chrome-video/) | Chrome でハードウェア動画デコード(フラグ 2 つ) | `thermal/` のバッテリー時 GPU 制限と組み合わせて使う |
| [`power-notes/`](power-notes/) | バッテリーの実測と、電力まわりの残り課題(メモ) | — |
| [`audio-jack/`](audio-jack/) | ヘッドホンジャックの検出 | 独立(上流の Realtek ドライバ) |
| [`windows-audio/`](windows-audio/) | **Windows のスピーカーの音:Surface APO の処理(作り直し)+ あなたの Windows にある D(空間オーディオ)の DLL を直接実行** | 独立 |
| [`speaker-amp/`](speaker-amp/) | スピーカー: Windows のアンプ DSP ファームとチューニングで鳴らす | 独立。teo さんの音声環境(UCM プロファイル、`n1x-sdw-settle`)と組み合わせて動く |
| [`speaker-tuning/`](speaker-tuning/) | スピーカー: 低音強調とリミッタの PipeWire フィルタ(任意) | 独立 |
| [`sdw-frame/`](sdw-frame/) | スピーカー、ヘッドホン、マイクを同時に使う(SoundWire のフレームを広げる) | **teo さんの `n1x-surface-audio` へのパッチ**(`soundwire-mtk`。ソースはコピーしていない) |
| [`gpu-power/`](gpu-power/) | NVIDIA の電力管理(nvidia-powerd、RATED_TDP)の調査メモと診断ツール | 独立 |
| [`firmware/`](firmware/) | デュアルブートでの Surface のファームウェア更新の当て方、変更を調べるツール、更新ごとの Linux への影響の記録 | 独立 |
| [`lid/`](lid/) | AC で蓋を閉じたら画面だけ消して動き続ける(バッテリー時はスリープ) | 独立 |
| [`health-check/`](health-check/) | `n1x-check`:Surface 特有の部分(モジュール、オーディオ、カメラ、スリープ、センサー)を1つのコマンドで確かめる | 独立 |

## カーネルの更新

linux-omarchy 7.3-3 と、2026-12-01 からは 7.3.6-20(Omarchy 4.6.0rc2)で確認しています。作者の機体で 7.3.6-20
に上げるときに必要だったことは次の通りです。

- **teo-casares さんの `n1x-surface-audio`(パッチ入りの `soundwire-mtk`)がビルドを拒否します。** 安全装置が標準
  ドライバの srcversion を比べていて、標準ドライバが変わったためです(HP OmniBook X 14 の構成が足されただけで、
  Surface 用の構成は入っていません)。Gist の `surface-ultra-mach.patch` は、新しい標準の `mtk-sdw-mach.c` に
  そのまま当たります。`drivers/soundwire/mediatek/` の新しい標準ソースにこのパッチを当て、安全装置の値を新しい
  標準の srcversion(7.3.6-20 では `7592F1C9B40DDD2FAE277A7`)にします。更新の前に済ませてください。Omarchy の
  フックは、更新の途中で `/usr/src` から DKMS モジュールを作り直します。
- **DKMS の版の名前にハイフンを入れないでください。** Omarchy の pacman フックは、`/usr/src/<名前>-<版>` を最後の
  ハイフンで切ります。そのため `n1x-rt1320-sdw/7.3-surface1` と `n1x-rt721-sdca/7.4-rc1` は作り直されません
  でした。今は `7.3.surface1` と `7.4rc1` にしてあり、`install.sh` が古い名前の登録を消します。
- **NVIDIA。** Omarchy の `nvidia-open-dkms 620.73.04-2` で、この GPU もシステムサスペンドを通るようになりました
  ([omarchy-pkgs #3898](https://github.com/omacom/omarchy-pkgs/pull/3898))。自前のパッチは不要です。
- **起動画面。** Omarchy は Plymouth を独自の起動画面に替えました。新しい起動画面は `plymouth.enable=0` を守ります
  (Plymouth の initramfs フックは守っていませんでした)。手書きの GRUB の項目にこの指定があると、ディスクの
  パスワードが文字の画面になります。ロゴの画面に戻すには、この指定を外します。
- ここにあるほかのモジュールは、変更なしでビルドでき、読み込まれました。

**Omarchy 4.6.0(2026-12-05)、linux-omarchy 7.3.6-29。**

- **更新のあとで `dkms` を入れ直してください。** 4.6.0 は `nvidia-open-dkms` をビルド済みの
  `linux-omarchy-nvidia-open` に置き換え、そのあと `dkms` を不要なパッケージとして削除します。動いているカーネル用に
  作ったモジュールは残るので起動はしますが、次のカーネル更新で、ここのモジュール(キーボード、音、カメラ)が
  作り直されません。`sudo pacman -S --asexplicit dkms` で入れておけば、消されなくなります。
- **`nvme.quirks` は不要になりました。** 7.3.6-29 には、この機体向けの DMI クワーク(パッチ `1119`)が入っていて、
  suspend-to-idle で SSD を止めます。この指定なしの短いサスペンドで確認しました(サスペンドは成功し、復帰時に SSD が
  初期化し直されます)。バッテリーで 16.7 時間眠らせたときの消費は、約 0.7 W でした。
- `soundwire-mtk` の srcversion のガードと、ここのモジュールは、7.3.6-29 でも変更なしでビルドできました。

**Omarchy 4.6.1(2026-12-10)、linux-omarchy 7.3.6-47、NVIDIA 620.85.02。**

- ここでの作業はありません。`soundwire-mtk` の srcversion のガードは通り(標準のドライバは変わっていません)、
  DKMS モジュール 12 個はすべて 7.3.6-47 向けにビルドされました。`/boot/n1x` も `95-n1x-extract-uki` フックが
  自動で更新しました。
- **620.85.02 でもサスペンドは動きます。** バッテリーでのスリープの消費は 0.69〜0.72 W で、以前と同じです。
  ウェイクタイマーによる 2 時間ごとの起床と再サスペンドも動きます。(1.8 W になったスリープが一度ありましたが、
  充電器がつながったまま充電されていない状態で入り、途中で抜いたものです。充電器をつないだままのスリープは、
  以前から消費が高めです。)
- 7.3.6-30 以降は、セキュアブートがオンのときにカーネルをロックダウンし、署名のないモジュールを読み込みません。
  ここの DKMS モジュールはすべて署名なしです。セキュアブートがオフなら(作者の機体はオフ)、何も変わりません。
- **復帰後 15 秒ほどロック画面が出ず、そのあと画面が消えます。** 復帰のたびに NVIDIA ドライバが
  `Flip event timeout on head 0` を 2 回出し、そのたびにコンポジタが 3 秒止まって、ロック画面が表示されません。
  Omarchy のロック画面は、復帰後 15 秒操作がないと画面を消す(`plugins/lock/Service.qml` の `resumeMs`)ので、
  バックライトが点いて、消えて、キーを押すとまた点く、という動きになります。ふたを開けたらキーを押してください。
  flip timeout の修正([omarchy-pkgs #4350](https://github.com/omacom/omarchy-pkgs/pull/4350))は 7.3.6-47 より
  あとに入りました。

**Linux 7.3.6 以降の「熱いスリープ」と、その回避策。** 7.3.6 を元にした最初のカーネル(linux-omarchy 7.3.6-1)から、
サスペンドが毎回「熱いスリープ」になります。SoC は Standby-DRIPS に入りますが、スリープのあいだずっと 0.5 秒ごとに
起こされ、消費は約 13 W です(正常なスリープは 1 W 未満)。原因は SSD です。7.3.5 までは、NVMe ドライバが
suspend-to-idle のたびに SSD を止めていました。`pm_suspend_via_firmware()` が、意図せず真になっていたためです。
7.3.6 の修正(`4785d5faa935` "PM: suspend: Do not call suspend_ops->begin()/end() for s2idle")以降は、SSD を
生かしたままにします。以前の動きに戻せば直ります。起動時の指定に `nvme.quirks=<ベンダー>:<デバイス>:simple_suspend`
を足してください(この機体の KIOXIA EXCERIA PLUS G4 は `1e0f:0033`。`lspci -nn` で確認できます)。7.3-3 から 7.3.6-20
までの作り置きのカーネルを 1 つずつ起動して突き止めました。詳細と道具は [`sleep-debug/`](sleep-debug/README_jp.md)
にあります。作者の機体は、この指定を付けた 7.3.6-20 で動かしています。NVIDIA とここのモジュールを全部読み込んだ状態で、
スリープのあいだ DRIPS に入りっぱなしに戻りました。

## 削除したもの

- `usb4/`(2026-11-12): linux-omarchy はドックの PCIe トンネルがある間だけトンネル用ルートポートを起こしておく
  (パッチ `1105`、7.3-3 にすでに入っている)ので、3 つのポートを常に起こしておく udev ルールは不要になりました。
- `power-button/install.sh` の `soc_button_array` ブラックリスト(2026-11-12): カーネル自身が `MSHW0040` を飛ばします。

入れていた場合: `sudo rm -f /etc/udev/rules.d/75-n1x-usb4-tunnel-pm.rules /etc/modprobe.d/n1x-no-soc-button-array.conf`

## ライセンス

GPL-2.0(LICENSE を参照)。`als/` の spi-hid のソースは linux-omarchy が取り込んでいる spi-hid パッチ群(Microsoft、
Google、Semihalf ほか)から取ったもので、変更点は各ファイルの先頭に書いてあります。
`audio-jack/` の rt721-sdca のソースは Realtek のもの(GPL-2.0-only)で、Linux v7.4-rc1 から無改変でコピーしています。
