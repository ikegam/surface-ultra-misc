# nvme-s2idle: サスペンドで SSD を止める(止めないと毎回「熱いスリープ」になる。Linux 7.3.6 以降)

(English: [README.md](README.md))

[surface-ultra-misc](../README_jp.md) の一部です。

## 問題

Linux 7.3.6 以降、Surface Laptop Ultra の suspend-to-idle は毎回「熱いスリープ」になります。SoC は最も深い状態
(Standby-DRIPS)に入りますが、スリープのあいだずっと 0.5 秒ごとに起こされます。消費は約 13 W です(正常なスリープ
は 1 W 未満)。本体が温かくなり、電池は数時間で空になります。復帰は正常なので、気づきにくい問題です。

原因は SSD です。NVMe の SSD を省電力状態のまま生かしておくと、SoC の電源管理が 0.503 秒ごとに DRIPS から抜けます
(ファームウェアの起床理由は r12 のビット 29。Linux から見える割り込みはありません)。サスペンドのときに SSD を止めれば、
SoC は DRIPS に入ったままになります。

- 7.3.5 までは、NVMe ドライバが suspend-to-idle のたびに SSD を止めていました。PSCI の機体では、そこで
  `pm_suspend_via_firmware()` が真になっていたためです。
- 7.3.6 でそれがなくなりました(`4785d5faa935` "PM: suspend: Do not call suspend_ops->begin()/end() for s2idle")。
- ファームウェアも D3 を求めていません。`\_SB.PCI2.RP0.NVME` は `StorageD3Enable = 0` です。

## 回避策: 起動時の指定

カーネルのコマンドラインに、自分の SSD の ID を入れて足します(`lspci -nn | grep -i nvme` で確認できます)。

```
nvme.quirks=1e0f:0033:simple_suspend
```

`1e0f:0033` は KIOXIA EXCERIA PLUS G4 です。SSD を換えたら、ID を書き換えてください。

## 修正: カーネルのパッチ

[`1119-nvme-pci-shut-the-drive-down-for-suspend-to-idle-on-the-Surface-Laptop-Ultra-and-ProArt-P16.patch`](1119-nvme-pci-shut-the-drive-down-for-suspend-to-idle-on-the-Surface-Laptop-Ultra-and-ProArt-P16.patch)
は、同じ指定を DMI の機種名で入れます。どの SSD でも効きます。対象は、この機種と ASUS ProArt P16 です。P16 では、
持ち主が同じ日に同じ問題を独立に見つけています。Linux 7.3.6 に当たり、Omarchy のカーネルに提案しています
([omarchy-pkgs #4271](https://github.com/omacom/omarchy-pkgs/pull/4271))。ビルドが通ることまで確認済みです。
効果そのものは、上の起動時の指定で確かめました。

## 突き止め方

Omarchy の作り置きのカーネルを [`../sleep-debug/kernel-try.sh`](../sleep-debug/README_jp.md) で 1 つずつ起動し、
`hot-sleep-bisect.sh` で 20 秒のサスペンドを測りました(ファームウェアの記録にある DRIPS の回数)。

| カーネル | サスペンド中の DRIPS の回数 | |
|---|---|---|
| 7.3-3、7.3-5、7.3-43、7.3-80 | 1〜2 回 | 正常 |
| 7.3.6-1、7.3.6-8、7.3.6-20 | 32〜66 回、各 0.503 秒 | 熱い |
| 7.3.6-20 + `nvme.quirks=1e0f:0033:simple_suspend` | 1 回 | 正常 |

最初に壊れた 7.3.6-1 は、カーネルを Linux 7.3 から 7.3.6 に載せ替えただけの版です。Wi-Fi、カードリーダー、音、USB4、
センサーハブ、カメラ、EC との通信、このリポジトリのモジュール全部を外しても、NVIDIA のドライバなしで起動しても、
結果は変わりませんでした。

ほかの N1X のノート PC でも同じことが起きている可能性があります。確かめたのは Surface Laptop Ultra だけです。
