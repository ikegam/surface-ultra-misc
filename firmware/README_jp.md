# firmware:Linux とのデュアルブートで Surface のファームウェアを更新する

(English: [README.md](README.md))

Linux を普段使いにしている Surface Laptop Ultra で、Microsoft のファームウェア(「System Hardware Update」)
を当てる方法と、更新で何が変わったかを調べる方法、それに、このマシンでの更新ごとの記録です。

## 当て方

ファームウェアは Windows Update からしか来ません(UEFI のカプセル更新)。デュアルブートだと、最初の試みが
黙って失敗しがちなので、次の手順で当てます。

1. Surface の UEFI 設定(音量アップ + 電源)で **Secure Boot をオンにする**。この機種の UEFI は、Secure
   Boot をオフにすると鍵を消してしまう(SetupMode=1)ので、オンに戻すときは Microsoft の鍵を選びます。
   Secure Boot がオフ(またはテスト署名がオン)だと、Windows はカプセルを準備するだけで UEFI に渡さず、
   ファームウェアのデバイスが Code 10 になり、`LastAttemptStatus` が 0xC0000058 になります。
2. Windows を起動して、充電器をつないだまま Windows Update を実行し、**再起動**します(シャットダウンでは
   なく)。Surface のロゴと進捗バーが出れば、当たっています。
3. 進捗バーが出なかったら、`restage-firmware.cmd`(管理者で実行)で、失敗したファームウェアのデバイスを
   入れ直してから、もう一度再起動します。
4. **Secure Boot をオフに戻す**(オンのままだと GRUB が起動しません)。

ファームウェアは、元の版には戻せません。

## 何が変わったか調べる

```
sudo ./snapshot.sh ~/fw/before    # 更新の前に、Linux で
sudo ./snapshot.sh ~/fw/after     # 更新のあとに
./compare.sh ~/fw/before ~/fw/after
```

`snapshot.sh` は、DMI、ESRT(部品ごとのファームウェアの版)、起動エントリ、Secure Boot の状態、ACPI
テーブル全部(DSDT と SSDT は読める形にしたものも)、dmesg、モジュール、パッケージ、DKMS の状態を保存
します。`compare.sh` は、変わったファームウェアと ESRT の版、新しくできた/変わった ACPI テーブルを一覧に
します。記録にはファームウェアの ACPI テーブルが入るので、手元だけに置いてください。

## このマシンでの記録

### 2026-11-14:200.0.9.0(UEFI 8.29.0)
- 上の手順で当てた。最初は Secure Boot オフのまま試して黙って失敗し、ここで手順が固まった。UEFI 7.3 →
  8.29.0、VBIOS 9A.0B.36.00.04 → 9A.0B.3C.00.01。カプセル5つが当たった。
- ACPI:DSDT の電源管理(PEPD)に新しいメソッドが増えた(サスペンドに関係)。SSDT3 の機能の扱いが
  変わった。オーディオ用の SSDT(`SsdtAud`)のアンプの初期化テーブルが書き換わった。
- Linux:普通に起動。害のないカーネルのメッセージ(`Failed to get value: 6100000`、起動ごとに9回)が
  増えた。音は正常。

### 2026-12-25:200.0.12.0 + 200.0.13.0(UEFI 8.53.1、SAM 6.68.146)
- 同じ手順で当てた。Secure Boot をオンにしたら、Windows Update が一発で当てた。
- ESRT:4つの部品が更新(UEFI、SAM、TCON、タッチ)。
- ACPI:新しいテーブル `RMEM`(デバッグ用のダンプ領域などを含むメモリ領域の一覧)が増えた。`SsdtAud`
  が変わった(左のアンプの初期化テーブルに21個の書き込みが増え、マイクの機能のテーブルが空になった)。
  FACP、FACS、BGRT、TPM2 はアドレスが変わっただけ。DSDT は変わっていない。
- Linux:
  - 普通に起動。`health-check/n1x-check` も PASS。
  - **アイドル中にファンが止まるようになった**(前は約 1330 rpm で常に回っていた)。負荷をかけたときの
    回り始めは遅くなった:40秒の CPU 負荷テストでは、SoC が約 98 °C になるまで止まったままで、そこから
    約 2900 rpm まで上がった。thermal/ の制限は働かなかった(必要なかった)。
  - `Failed to get value: 6100000` が起動ごとに約30回に増えた。害はない。
  - アンプの ACPI の初期化テーブル(`speaker-amp/` の `acpi_init=1`、任意)は、新しいテーブルでも
    スピーカーがビリつく。通常の設定には影響なし。
  - そのあと、スリープの問題は出ていない(SAM の更新は「予期しない再起動」の修正)。
