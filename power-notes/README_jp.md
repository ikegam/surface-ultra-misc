# power-notes: バッテリーの実測と残りの手がかり

(English: [README.md](README.md))

[surface-ultra-misc](../README_jp.md) の一部です。インストーラーではなくメモです。バッテリーで測ったことと、まだ残って
いる課題を書いています。カーネル 7.3.8-26-omarchy、UEFI 8.53.1 / SAM 6.68.146、NVIDIA 620.85.02(PR #5579 版)、
2026-12-28。

## 電力の行き先(バッテリー、`BAT1/power_now` で測定)

| 状態 | 消費電力 |
|---|---|
| 普段使い(ブラウザ、ターミナル) | 17〜20 W(90.4 Wh で約 5 時間) |
| Chrome で Zoom、カメラあり | 約 23 W |
| YouTube、CPU デコード(以前) | 21〜22 W |
| YouTube、GPU デコード、上限なし | 27.3 W |
| YouTube、GPU デコード、GPU 600 MHz 上限 | 20.9 W |
| バックライト 100 % / 52 % / 0 %、操作なし | 23.9 / 17.5〜17.9 / 16.6 W |

- いつもの 52 % ならバックライトは約 1 W。100 % にすると約 6 W 増えます。
- バックライトを消しても 16.6 W 残ります。SoC(`\_TZ.PSOC`)が約 8 W、残りはその外(LPDDR、3270x2180 のパネルの
  駆動回路、常時オンのコントローラー、NVMe、Wi-Fi)です。
- ソフト側は問題ではありません。CPU は許される一番深い待機状態まで入っていて、素の状態のトレースでも CPU 間の呼び出し
  (IPI)は毎秒約 800 回と普通でした。

## バッテリー向けに変えたこと(2026-12-28)

- [thermal/](../thermal/): バッテリー時は GPU を 600 MHz に制限。Chrome のハードウェアデコードが GPU を P0・2340 MHz
  まで上げるためです。300 MHz にしても下がりません。P0 はクロックに関係なく 3〜4 W かかります。
- [display-power/](../display-power/): バッテリー時は 60 Hz + VRR(パネルの EDID は 24〜120 Hz の可変リフレッシュ)。
  約 0.4 W。
- [chrome-video/](../chrome-video/): Chrome は `nvidia-drm` では VA-API を使いません。
  `VaapiIgnoreDriverChecks,VaapiOnNvidiaGPUs` で H.264 / VP8 / VP9 / HEVC / AV1 のデコードが有効になります。
- [wifi-powersave/](../wifi-powersave/): Omarchy 自身のルールが、確認済みでない無線(MT7925 も含む)ではバッテリー時に
  Wi-Fi 省電力を切ってしまいます。こちらのルールがその後に動くようにしました。

## 共有する価値のある発見

- この Surface の SoC 電力上限(MediaTek SPBM ブロック `\_SB.MTEL`、`0x1C238000`、オフセットは
  NVIDIA/open-gpu-kernel-modules#1521 から): PL1 80 W、PL2 95 W、GPU 予算 88 W。AC でもバッテリーでも同じで、OS 用の
  欄は未設定。そこにある Lenovo(25 W)と違い、ここでは何も絞られていません。
- CPU の待機状態 LPI-5 と LPI-6 は目標滞在時間が 0xFFFFFFFF µs で、s2idle 専用です。動作中の一番深い状態は LPI-4。
  不具合ではありません。
- ACPI の PEP 表(`\_SB.PEPD` の `_DSM`、76 デバイス)は、4 つの xHCI コントローラー(USB0/1/2/5)と USB4 ホスト
  (UBF0〜2)を、使っていないときは D3 にする対象に挙げています。Linux ではルートハブやルーターは眠りますが、コント
  ローラー自体はランタイム PM が「unsupported」のまま常時オンです。Omarchy の改造版 `mtk_pwrap` はこの表をすでに読み、
  各デバイスを SSPM の SCMI デバイス番号に対応付けています(USB0〜5 = 0x0〜0x5、UBF0〜3 = 0x6〜0x9)。
- NPU(DLA): UEFI 8.53.1 でも、DLA の HFRP の通信口はファームが起動していません(8.29 と同じ)。

## 残りの手がかり

1. ~~使っていない xHCI コントローラーの電源オフ~~: 2026-12-29 にバッテリーで測定。何もつながっていない xHCI 3 つ
   (USB0〜2)をドライバから切り離しても(IPPC と PHY を停止、Power Wrap を解放)、ノイズ以上の差は出ませんでした
   (19.4 W → 21.2 W → つなぎ直して 20.6 W)。NVIDIA の xhci-mtk-v2 はランタイム PM をわざと無効にしており、Omarchy は
   SSPM が元に戻さないため USB4 ルーターを常時オンにしています。残りの電力はここではありません。
2. ~~PowerMizer で GPU を P0 に上げない~~: 2026-12-29 に試しました(`NVreg_RegistryDwords="PowerMizerEnable=0x1;
   PerfLevelSrc=0x2222;PowerMizerDefault=0x3;PowerMizerDefaultAC=0x3"`)。設定はドライバに届きますが、GSP は待機中でも
   GPU を P0・約 280 MHz(2.4 W)に置くようになり、P8(1.2〜1.5 W)に下りなくなりました。逆効果なので戻しました。
3. Wi-Fi 省電力の上書きを Omarchy に報告する。
