# speaker-tuning: 低音強調とリミッタの PipeWire フィルタ

(English: [README.md](README.md))

[surface-ultra-misc](../README_jp.md) の一部です。

任意で、`speaker-amp` の上に重ねる。スピーカーの補正は、アンプの DSP(speaker-amp)が左右別に行う。足りないのは
音の厚み。ここでは、本体スピーカーの手前に低音強調(Calf)と頭打ちのリミッタ(LSP)を PipeWire の filter-chain
(`surface-ultra-speaker.conf`)として入れる。WirePlumber の smart filter なので、スピーカーで鳴る音はすべてここを通り、
既定の出力はスピーカーのまま。ヘッドホンには影響しない。

```
cd speaker-tuning
./install.sh                # 事前に: sudo pacman -S lsp-plugins-lv2 calf
./install.sh --no-restart   # 次のログインから有効
./uninstall.sh
./spfilter off|on|toggle    # 素のスピーカーと聞き比べる(PipeWire は再起動しない)
```

PipeWire を再起動したあとは、画面共有が壊れないようにデスクトップのポータルも再起動する。

**グラフの出どころ。** Windows の Dolby ドライバには、この機種用のチューニング
(`SOUNDWIRE_SDCAFUNCTION_10_MAN_025D_FUNC_1320_SUBSYS_308E10EC.xml`)がある。以前の `install.sh` は、これを Windows の
パーティションから読み、[speaker-tuning-to-easyeffects](https://github.com/antoinecellerier/speaker-tuning-to-easyeffects)
(MIT)で変換していた。ただ、このチューニングはスピーカー EQ(`audio-optimizer`)もグラフィック EQ も低音強調も無効で、
レギュレータのしきい値も中立。変換したインパルス応答は平ら(4 kHz 以下で ±0.4 dB、12 kHz で -1.4 dB、左右同一)で、
効いていたのは変換ツールが付ける低音強調とリミッタだけだった。いまは、そのグラフから畳み込みを外したものを同梱して
いる。Windows のものは何も要らない。聞いた限り音は同じ(2026-12-04 に比較)。`install.sh` は以前の版のファイル
(`Dolby_*.conf`、`Dolby_*.irs`、キャッシュした XML)を消す。

変換結果からの変更点: リミッタ前の +4 dB(`volmax`)と自動レベル調整(ALR)をなくした。ALR はボーカルごと全体の音量を
上下させていた(減った分は speaker-amp のアンプ音量 85 でアナログ側で補う)。リミッタは -1 dBFS の頭打ちだけ。低音強調は
3.98 から 2 に弱めた。低音強調は Windows ではオフだが、外すとこの筐体の厚みが消える。

**試して採用しなかった音作り**(2026-12-04、候補をその場で切り替えて耳で比較)。低音強調とリミッタの間に EQ
(120 Hz のローシェルフ +4 dB、3 kHz 付近 +2.5 dB、8 kHz のハイシェルフ +6 dB)を入れたものが候補の中では一番
だったが、既定は素のグラフのままにした。このスピーカーの音作りには、実機での測定と耳が要る。この機種向けの
もっと良いチューニングを誰かが公開したら、ここに入れるのはそれ。

**低音強調がしていること**(フィルタの出力で測定。入力は 60 Hz 0.25 + 1 kHz 0.1): 60 Hz は 0.89、つまりリミッタの
上限まで上がり、第 3 高調波は 0.05。倍音の付加というより、リミッタで押さえた強い低音ブースト(約 +11 dB)として働いて
いる。[bankstown](https://github.com/chadmed/bankstown)(Asahi Linux の心理音響的な低音プラグイン)を MacBook Air の値で
使うと逆で、基音は保つか削り、少量の倍音を足す(60 Hz は 0.18〜0.25、第 3 高調波は 0.01 以下)。採用していない。フィルタの手前でのステレオの
広げ(差成分 +4〜+12 dB、1 段のクロストークキャンセル、左右 0.6 ms の遅延、オールパスによる位相ずらし)は、この
スピーカーではほとんど差が出なかった。

**再生開始の遅れ。** しばらく無音だと PipeWire がスピーカーを閉じ、アンプも省電力に入る。リンクと 2 台のアンプ、
その DSP を起こすのに約 2 秒かかるので、最初の音が遅れる。ここではこれが既定のままで良い。speaker-amp が再生開始の
たびに両方の DSP を確認するし、閉じればアイドル時に約 0.8 W 減る。遅れが気になるなら `./no-suspend.sh on` で
スピーカーを開いたままにできる(WirePlumber のルール `wireplumber/51-speaker-no-suspend.conf`)。`./no-suspend.sh off`
で戻る。
