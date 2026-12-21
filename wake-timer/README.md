# wake-timer: wake every two hours so a long sleep does not reset the machine

(日本語: [README_jp.md](README_jp.md))

Part of [surface-ultra-misc](../README.md).

**Status (2026-11-29): installed on the author's machine. The test passed: the timer woke it from s2idle after 120 s
(one continuous 114.8 s sleep). First long sleep, 2026-11-29 15:55 to 11-30 11:11 (19.3 h, battery, lid closed): 9 timer wakes two hours apart,
each back to sleep by itself, normal wake at the end, battery 76% at the first timer wake and 64% at the end.**

## The problem

A sleep that stays in the deepest state for about ten hours resets the SoC at the next wake. The first boot after
that hangs after GRUB, and a second long press of the power button is needed.

On the author's machine, every suspend that did not come back between 2026-11-14 and 11-27 had lasted 10.3 h or more
(9 cases, 10.3 to 35.2 h), and every sleep that came back had lasted 9.0 h or less. The one exception, 10.9 h, was a
sleep that kept waking every 0.5 s and so never stayed in the deep state. Other N1X laptops show the same limit:

- ASUS ProArt P16: up to 6.8 h fine, 9.7 h and more reset at the wake, on battery and on AC, with the same firmware
  error record (BERT) as here ([omarchy-pkgs #1958](https://github.com/omacom/omarchy-pkgs/pull/1958), comment of
  2026-11-27).
- Lenovo Yoga 9 16N1X11: 8.9 h fine, 10.3 h and 14 h dead
  ([amurgola/yoga-9-16n1x11-linux](https://github.com/amurgola/yoga-9-16n1x11-linux), `docs/hardware-notes.md`).

The cause is not known. `sapd-lps0`, `osi-idle`, the lid hook and the NVIDIA driver version made no difference.

## The workaround

`n1x_wake_timer` is amurgola's module from the Yoga repository above (`hw/waketimer`, GPL-2.0). This copy only
changes the DMI match. The machine has no wake alarm that works (rtc-efi cannot wake it), so the module uses a spare
memory-mapped timer frame of the SoC (GTDT frame 1, 0x1C450000, GSI 731) as a wake source. The Surface GTDT lists
the same block, frames and interrupts as the Yoga.

- The module arms the timer at every suspend (`period`, default 7200 s).
- The sleep hook sees a wake by the timer and suspends again once the speaker amps are quiet: 15 s after the wake
  at the earliest, when the RT1320 amps have logged nothing for 10 s, 2 minutes at the latest. (Suspending while
  the amps were still reloading their DSP firmware hung the machine once.) It stays awake if the lid changed state
  in the meantime.
- Each timer wake adds a `wake-timer:` line to `/var/log/n1x-sleep.log`.
- **s2idle guard** (added here, not in the Yoga module): some sleeps never settle. The SoC leaves its deepest state
  every ~0.5 s on its own and Linux goes straight back, for the whole sleep: about 15 W, hot in a bag (2026-12-17 and
  12-21, an hour each, on AC and on battery; cause unknown). A kprobe on `timekeeping_resume()`, which runs once per
  such cycle, counts them; after `guard_cycles` (120, about a minute) the module fires the timer at once, so the
  sleep ends like a timer wake and the hook suspends again. The kernel log gets `s2idle guard: N wake cycles in T s`,
  and the hook writes the cycle count of every sleep (`s2idle cycles in that sleep:`) to the log.

With the lid open, the screen comes on for that time.

## Install

```sh
sudo ./install.sh          # period 7200 s
sudo ./wake-test.sh        # fires once awake, then suspends and wakes after 120 s
sudo ./guard-test.sh       # s2idle guard: a suspend that ends by itself at the first cycle
```

`sudo ./install.sh 0` loads the module without periodic wakes. `sudo ./uninstall.sh` removes everything.

Parameters in `/sys/module/n1x_wake_timer/parameters/`: `period` (seconds, armed at every suspend), `seconds` (write
N to fire once in N s, 0 to cancel), `fires` (timer wakes so far), `guard_cycles` (0 = guard off), `guard_fires`
(guard wakes so far), `last_cycles` (s2idle cycles of the last suspend).
