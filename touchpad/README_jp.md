# touchpad: クリックの感触(振動の強さ、押す力)

(English: [README.md](README.md))

Elan 04F3:3358 のハプティックタッチパッドには、Windows の「タッチパッドの強さ」
「クリックの力」と同じ標準 HID の設定が 2 つある。

| フィーチャーレポート | 設定 | 範囲 |
|---|---|---|
| 0x41 | Haptic ページ、Intensity | 0-100 |
| 0x40 | Digitizer 0xB0、押下しきい値 | 1-3 (110 / 150 / 190 g) |

```
sudo ./surface-touchpad-haptics                # 表示(強さはファームウェアが返さないので書き込みのみ)
sudo ./surface-touchpad-haptics set -i 60      # 振動の強さ
sudo ./surface-touchpad-haptics set -f 1       # 軽いクリック
```

ファームウェアの既定値(押す力 2)が Windows と同じ。この機体では強さ 20 と 100 の差は小さい。
値は電源を切ると戻る。自動で入れ直す仕組みはまだない(`apply` は
`/etc/surface-touchpad.conf` の `intensity=` / `force=` を読むので、起動時や復帰時のフックに使える)。

強さの設定を最初に見つけたのは Force67 さんの NixOS モジュール
(github.com/Force67/surface-laptop-ultra)。このツールは HID レポート記述子から独自に書いた。
