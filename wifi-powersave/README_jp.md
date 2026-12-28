# wifi-powersave: バッテリー時だけ Wi-Fi の省電力

(English: [README.md](README.md))

[surface-ultra-misc](../README_jp.md) の一部です。

Omarchy は Wi-Fi の省電力を常に切っています(NetworkManager の `wifi.powersave=2`)。バッテリー時に入れると、この機械
(MT7925)ではアイドル時に約 0.4 W 減ります。`surface-wifi-powersave` は `ADP1` が外れていれば省電力を入れ、AC なら
切ります。AC の抜き差しで udev ルールが、接続が上がったあとで NetworkManager の dispatcher スクリプトが呼びます
(そのとき NetworkManager が設定を戻すため)。

Omarchy 自身の `99-omarchy-wifi-powersave.rules` も抜き差しのたびに動き、動作確認済みでない無線(MT7925 も含む)では
バッテリー時に省電力を切ってしまいます。そこで udev ルールは `systemd-run` で 3 秒遅らせて `surface-wifi-powersave`
を呼び、最後に設定する側になるようにしています。

```
cd wifi-powersave
sudo ./install.sh      # すぐ反映。iw が必要
sudo ./uninstall.sh    # 切った状態に戻す
```
