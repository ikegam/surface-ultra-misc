#!/bin/bash
# Test the s2idle guard of the installed n1x_wake_timer: with guard_cycles=1 the first s2idle
# cycle fires the timer, so a suspend should end by itself within a few seconds. The machine
# stays awake after the test; guard_cycles and period are put back.
#   sudo ./guard-test.sh
set -u
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
P=/sys/module/n1x_wake_timer/parameters
[ -r $P/guard_fires ] || { echo "n1x_wake_timer has no s2idle guard; run install.sh first"; exit 1; }
journalctl -k -b --no-pager | grep -q 's2idle guard on' || { echo "the guard's kprobe is not registered (see journalctl -k | grep n1x_wake_timer)"; exit 1; }
gc=$(cat $P/guard_cycles); period=$(cat $P/period)
flag=/run/n1x-wake-timer.stay-awake
trap 'echo "$gc" > $P/guard_cycles; echo "$period" > $P/period; rm -f $flag' EXIT

g0=$(cat $P/guard_fires)
before=$(cat /sys/power/suspend_stats/success)
start=$(date +%s)
touch $flag
echo 0 > $P/period
echo 1 > $P/guard_cycles
echo "suspending now; it should wake by itself within a few seconds (do not touch the laptop)"
sleep 2
systemctl suspend
while [ "$(cat /sys/power/suspend_stats/success)" = "$before" ]; do sleep 1; done
sleep 2
slept=$(( $(date +%s) - start ))
if [ "$(cat $P/guard_fires)" = $((g0 + 1)) ]; then
	echo "ok: the guard woke the machine after ${slept} s (cycles: $(cat $P/last_cycles))"
else
	echo "FAILED: woke after ${slept} s, but not by the guard"
fi
journalctl -k -b --no-pager | grep -E 'n1x_wake_timer|PM: suspend' | tail -4
