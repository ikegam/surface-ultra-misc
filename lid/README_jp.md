# lid: AC のときは蓋を閉じても画面だけ消して動き続ける

(English: [README.md](README.md))

AC につないでいるときは、蓋を閉じてもスリープせず(CPU と GPU は動いたまま。長い処理や SSH 用)、
内蔵パネルだけを消します。バッテリーのときは、今までどおり蓋を閉じるとスリープします。

- logind: Omarchy の `30-lid-external-power.conf` が、すでに `HandleLidSwitchExternalPower=ignore`、
  `HandleLidSwitch=suspend` にしています。AC 時を `suspend` にする独自の上書きがあれば消して、
  `sudo systemctl reload systemd-logind` で反映します(ログアウト不要)。
- Hyprland: Omarchy の蓋のバインドは、ロックと外部ディスプレイの処理だけです。外部ディスプレイが
  ないと内蔵パネルは点いたままです。`n1x-lid` は `omarchy-system-lid-close/open` を呼んだうえで、
  DPMS で eDP-1 を消す/点けるだけのラッパーです。

## インストール

```
install -m755 n1x-lid ~/.local/bin/n1x-lid
```

`~/.config/hypr/bindings.lua` の末尾に追記して、`hyprctl configerrors` で確認します。

```lua
o.rebind("switch:on:Lid Switch", nil, "n1x-lid close", { locked = true })
o.rebind("switch:off:Lid Switch", nil, "n1x-lid open", { locked = true })
```

2026-12-29 に確認: AC で一晩 4.5 時間蓋を閉じて、スリープなし・画面オフ・表面 35 ℃。
