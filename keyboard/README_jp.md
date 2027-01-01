# keyboard: Caps Lock の遅れ、バックライト

(English: [README.md](README.md))

[surface-ultra-misc](../README_jp.md) の一部です。

内蔵キーボードの LED は HID over I2C の遅い書き込みの向こうにあり、LED のトリガー `kbd-capslock` がキー状態に連動して
書き込むたびに Caps Lock の処理自体が遅れます。`73-surface-capslock-led.rules` は内蔵キーボードの Caps Lock LED の
トリガーを `none` にします。LED は点かなくなりますが、遅れはなくなります。

```
cd keyboard
sudo ./install.sh      # すぐ効く。再起動不要
sudo ./uninstall.sh
```

**キー再マップを挟むと連打になる。** この機種のキーボードは、キーを離した報告がまれに大きく遅れ(数百 ms)、次のキーを
押した報告の約 15 ms 前にようやく届きます(原因は調査中。GPIO の割り込み EINT 139 の扱いを疑っています)。キーボードの生の入力を記録すると
20 ms 未満の押下は 1 回もありませんでしたが、keyd を通した仮想キーボードでは 3〜17 ms の押下が何回も出ていて、連打に
見えていました。Caps→Ctrl などは keyd を使わず、Hyprland の `kb_options = ctrl:nocaps` やキー割り当てで行うのが安全です。

## バックライト

`surface-kbd-backlight`(systemd サービス)は、キーボードのバックライトを LED `surface::kbd_backlight` として見せます
(段階 0〜3。明るさキーや `brightnessctl` で操作できます)。キーボードの hidraw(HID 045E:0CC7、レポート 0xD5/0xD6)だけを
読み書きし、キーボード自体は掴みません。

- **放置で消灯**: キー入力が 30 秒ないと消え、次のキーで戻ります(約 0.3 W)。
- **復帰時と蓋を開けたときの送り直し**: s2idle から戻ったあとと、スリープせずに蓋を閉じたあと(電源につないでいると蓋は
  画面を消すだけ。[`lid/`](../lid/) 参照)は、ファームウェアが明るさの値を保ったまま LED を消したままにし、バックライト
  キーでも戻りません。サービスが 0 を書いてから元の値を書き直すと戻ります。そのときの値が 0(ロック画面が消すため)なら、
  10 分以内の次の値の変更(ふつうはロック解除)で同じことをします。

```
cd keyboard
sudo ./install-backlight.sh
sudo ./uninstall-backlight.sh
```
