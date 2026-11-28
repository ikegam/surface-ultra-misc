#!/bin/bash
# Test the installed n1x_wake_timer: (1) does the timer fire while awake, (2) does it wake the
# machine from s2idle. The machine stays awake after the test wake.
#   sudo ./wake-test.sh [seconds, default 120]
# Based on wake-test.sh from https://github.com/amurgola/yoga-9-16n1x11-linux.
set -u
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
SECS=${1:-120}
P=/sys/module/n1x_wake_timer/parameters
[ -r $P/fires ] || { echo "n1x_wake_timer is not loaded; run install.sh first"; exit 1; }
period=$(cat $P/period)
flag=/run/n1x-wake-timer.stay-awake
trap 'echo 0 > $P/seconds; echo "$period" > $P/period; rm -f $flag' EXIT

f0=$(cat $P/fires)
echo 5 > $P/seconds; sleep 7
if [ "$(cat $P/fires)" != $((f0 + 1)) ]; then
	echo "STEP 1 FAILED: the timer did not fire while awake; not suspending"
	grep n1x-wake /proc/interrupts
	exit 1
fi
echo "step 1 ok: the timer fired while awake"

before=$(cat /sys/power/suspend_stats/success)
start=$(date +%s)
touch $flag
echo 0 > $P/period          # the periodic arming would replace the test alarm
echo "$SECS" > $P/seconds
echo "suspending now; do not touch the laptop for $((SECS + 30)) s"
sleep 2
systemctl suspend
while [ "$(cat /sys/power/suspend_stats/success)" = "$before" ]; do sleep 1; done
sleep 2
slept=$(( $(date +%s) - start ))
if [ "$(cat $P/fires)" = $((f0 + 2)) ]; then
	echo "step 2 ok: the timer woke the machine after ${slept} s (set to ${SECS} s)"
else
	echo "STEP 2 FAILED: woke after ${slept} s, but not by the timer"
fi
journalctl -k -b --no-pager | grep -E 'n1x_wake_timer|PM: suspend' | tail -4
