# display-power: バッテリー時は 60 Hz + VRR

(English: [README.md](README.md))

[surface-ultra-misc](../README_jp.md) の一部です。

内蔵の LG パネル(3270x2180)は 120 Hz と 60 Hz を持ち、EDID では 24〜120 Hz の可変リフレッシュ(Adaptive-Sync)に対応
しています。Omarchy は常に 120 Hz・VRR オフで動かします。これはバッテリー時に 60 Hz・VRR オンに切り替え、止まった画面は
24 Hz 近くまで落ちるようにします。AC に戻すと 120 Hz・VRR オフに戻します。バッテリーで YouTube 再生中に測ると
(2026-12-28)、120 Hz 21.8 W → 120 Hz + VRR 21.5 W → 60 Hz + VRR 21.4 W と、効果は小さいながら毎回いちばん低くなりました。

仕組み:

- `63-surface-display-power.rules`: `ADP1` が変わると udev が `surface-display-power-trigger` を呼びます。
- trigger はログイン中の各セッションでユーザーサービス `surface-display-power.service` を起動します。このサービスは
  ログイン時にも動きます。
- `surface-display-power` は `ADP1/online` を読み、`hyprctl eval` でモードと `misc.vrr` を設定します。すでに目的の
  リフレッシュレートなら、モード変更(画面の再設定)はしません。

```
cd display-power
sudo ./install.sh      # すぐ反映
sudo ./uninstall.sh
```

Hyprland の設定を読み直すと、パネルや monitors.lua のリフレッシュレートに戻ってしまいます。`~/.config/hypr/monitors.lua`
の他の `hl.monitor` の行の後に次を足すと、読み直したときも電源に合わせたレートになります:

```lua
-- display-power: 60 Hz + VRR on battery, 120 Hz without VRR on AC
local function surface_on_ac()
  local f = io.open("/sys/class/power_supply/ADP1/online")
  if not f then return true end
  local v = f:read("*l")
  f:close()
  return v == "1"
end
hl.monitor({ output = "eDP-1", mode = surface_on_ac() and "3270x2180@120" or "3270x2180@60", position = "0x0", scale = 1.66667 })
hl.config({ misc = { vrr = surface_on_ac() and 0 or 1 } })
```

画面パネルで保存した設定は `monitors.lua` より優先されます。内蔵パネルのリフレッシュレートがパネルに保存されている
場合(`~/.local/state/omarchy/monitors/settings` の `LG Display` の行の最初の欄)、その欄を空にしてください。

注意: ここでは切り替えで Chrome は落ちませんでしたが、この機械では以前、画面の再設定で Chromium が落ちたことがあります。

## 色: Windows の Surface プロファイル

パネルは 10 bit の広色域 LGD パネル(Display P3 程度、全面 1000 nit、ピーク 2000 nit)。Hyprland は既定で sRGB として
扱うので、sRGB の内容が派手に出る。Windows の既定は「Enhanced」プロファイル。プロファイルは自分の Windows から
コピーする(Microsoft のファイルなのでこのリポジトリには入れていない):

```
sudo mount -o ro /dev/nvme0n1p3 /mnt/win     # 自分の Windows パーティション
mkdir -p ~/.local/share/icc
cp /mnt/win/Windows/System32/spool/drivers/color/Surface*.icm ~/.local/share/icc/
```

`~/.config/hypr/monitors.lua` の内蔵パネルの行にプロファイルと 10 bit を足す:

```lua
hl.monitor({ output = "eDP-1", mode = "preferred", position = "0x0", scale = 1.66667,
  bitdepth = 10, icc = os.getenv("HOME") .. "/.local/share/icc/SurfaceEnhanced.icm" })
```

`SurfaceVivid.icm` が Windows の「Vivid」、`SurfaceHDR.icm` は HDR 用。`hyprctl monitors` で `XBGR2101010` になっていれば 10 bit。
