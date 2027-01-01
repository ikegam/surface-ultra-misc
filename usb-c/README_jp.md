# usb-c: USB-C ポートと充電器の情報(UCSI)

(English: [README.md](README.md))

USB-C の PD コントローラは EC の向こうにある。EC は UCSI 1.2 の窓口を SAM HID
インスタンス 7(045E:0C97)として出していて、Windows は SurfaceUcmUcsiHidClient.sys
で使っている。これを入れると:

- `/sys/class/typec/port0..2`: データ/電源の役割、接続先、ケーブル、PD リビジョン
- `/sys/class/usb_power_delivery/pd*`: 供給側・受電側の能力
- `/sys/class/power_supply/ucsi-source-psy-*`: 充電器との契約(90 W PD 充電器なら 20 V / 4.5 A など)

```
sudo ../ssam-helper/install.sh   # SAM HID インスタンス 7 のノードを登録
sudo ./install.sh                # DKMS モジュール surface_ucsi を入れて読み込む
```

読み込み時に 1 回出る `GET_CABLE_PROPERTY failed (-5)` は無害。

## 出典

`surface_ucsi.c`(GPL-2.0)は Force67 さんの NixOS モジュール
[github.com/Force67/surface-laptop-ultra](https://github.com/Force67/surface-laptop-ultra)
(`pkgs/surface-ucsi`)のものをそのまま使っている。`ucsi.h` は Linux 7.3.8 の
`drivers/usb/typec/ucsi/ucsi.h`(ヘッダパッケージに入っていないため同梱)。
`ssam-helper` の SSAM ノードは同じく `ssam-ucsi-node.patch` に沿っている。
