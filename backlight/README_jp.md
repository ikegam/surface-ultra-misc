# backlight: 明るさの自動調整

(English: [README.md](README.md))

[surface-ultra-misc](../README_jp.md) の一部です。

`n1x-auto-brightness` は、照度センサーに合わせて画面の明るさを変えます。NVIDIA ドライバが持つ明るさ調整
(`/sys/class/backlight/nvidia_0`。Omarchy 4.6.0rc2 以降、明るさのキーとスライダーもこれを使います)に書き込み、
この機体の Windows の lux → nits の曲線に従います。センサーは、センサーハブ(`n1x-spi-hid`)の先にある IIO
デバイス `als` です。

- キーやスライダーで変えた分は、曲線からのずれ(オフセット)として覚え、再起動後も引き継ぎます。
- 1% ずつ、1 秒に最大 5% 動かします。3% 未満の差は無視します。
- ふたを閉じているあいだは何もしません。サスペンドのあいだは、スリープフックがサービスを止めます。2026-12-02 に、
  ふたを閉じた 3 秒後のサスペンドが、タスクを凍結する前の段階で止まりました。最初の版が、暗くなったセンサーに
  合わせて明るさを下げている最中でした。本体は、カバンの中で起きたままでした。明るさの書き込みが NVIDIA
  ドライバのサスペンドとぶつかったのが原因と疑っていますが、証明はできていません。
- `echo 0 | sudo tee /var/lib/n1x-auto-brightness/auto` で切れます。`1` で戻ります。
- ドライバは 0〜100 を 20〜400 nits に割り当てているので、曲線は約 2,000 lux で上限に達します。

```sh
sudo ./install.sh
```

`install.sh` は、teo-casares さんの `n1x-edp-backlight` が入っていれば、止めて無効にします。あの常駐プログラムは
パネルの輝度を自分で設定し、ドライバが変えるたびに自分の値に書き戻します。そのため、Omarchy 4.6.0rc2 では、キーや
スライダーで変えても横から戻されるように見えました。`sudo ./uninstall.sh` でサービスを外せます。

## 以前の構成

`n1x-edp-backlight-auto.patch` は、同じ自動調整を `n1x-edp-backlight` に足すパッチです(スクリプトは
[Gist](https://gist.github.com/teo-casares/8b64949638e1952602a7f435bb34d5b8) から取ります。手順はパッチの
ヘッダにあります)。明るさのキーがあの常駐プログラムの LED(`nvidia_0::lcd_backlight`)を動かす構成、つまり
Omarchy 4.6.0rc2 より前でだけ使ってください。
