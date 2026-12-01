#!/bin/bash
# Find what makes a suspend "hot" (one CPU leaving s2idle every 0.5 s): suspend for 20 s
# several times, each time with one thing switched off, and count the s2idle entries of the
# busiest CPU. A good sleep has 1-2, a hot one about two per second.
# Needs n1x_wake_timer (../wake-timer) to wake the machine. Do not touch the laptop while it runs.
#   sudo ./hot-sleep-bisect.sh [test ...]      # default: all tests, about 4 minutes
# Result: /var/log/n1x-hot-sleep-bisect.log
set -u
export LC_ALL=C
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
P=/sys/module/n1x_wake_timer/parameters
[ -r $P/fires ] || { echo "n1x_wake_timer is not loaded"; exit 1; }
LOG=/var/log/n1x-hot-sleep-bisect.log
SECS=20
AMP=/usr/local/sbin/surface-ultra-amp-recover
NVME=/sys/class/nvme/nvme0/power/pm_qos_latency_tolerance_us
period=$(cat $P/period)
flag=/run/n1x-wake-timer.stay-awake
trap 'echo 0 > $P/seconds; echo "$period" > $P/period; rm -f $flag' EXIT
touch $flag
echo 0 > $P/period

s2snap() { for c in /sys/devices/system/cpu/cpu[0-9]*; do echo "${c##*/} $(cat "$c"/cpuidle/state*/s2idle/usage 2>/dev/null | awk '{s += $1} END {print s + 0}')"; done | sort; }
say() { echo "$(date '+%F %T') $*" | tee -a $LOG; }

# one 20 s suspend; prints the s2idle entries of the busiest CPU
cycle() {
	local before start
	before=$(cat /sys/power/suspend_stats/success)
	s2snap > /run/n1x-bisect-pre
	start=$(date +%s)
	echo $SECS > $P/seconds
	systemctl suspend
	while [ "$(cat /sys/power/suspend_stats/success)" = "$before" ]; do
		sleep 1
		[ $(( $(date +%s) - start )) -gt 120 ] && { echo "no-suspend"; return; }
	done
	sleep 5
	s2snap | join /run/n1x-bisect-pre - | awk '{d = $3 - $2; if (d > m) m = d} END {print m + 0}'
}

run() {  # run <name> <setup command> <restore command>
	say "test $1: setup"
	eval "$2" >> $LOG 2>&1
	sleep 2
	n=$(cycle)
	eval "$3" >> $LOG 2>&1
	sleep 3
	if [ "$n" = no-suspend ]; then v="did not suspend"; elif [ "$n" -le 4 ]; then v="GOOD"; else v="hot"; fi
	say "result $1: $n s2idle entries in ${SECS} s -> $v"
}

tests=${*:-baseline nvme radio modules buttons amp}
say "=== $(uname -r), tests: $tests"
for t in $tests; do
	case $t in
	baseline) run baseline true true ;;
	nvme)     old=$(cat $NVME); run nvme "echo 100000 > $NVME" "echo $old > $NVME" ;;
	radio)    run radio "rfkill block all" "rfkill unblock all" ;;
	amp)      run amp "$AMP pre" "$AMP post; sleep 15" ;;
	modules)  run modules "rmmod n1x_sapd_lps0 n1x_sleep_trace" "modprobe n1x_sapd_lps0; modprobe n1x_sleep_trace" ;;
	buttons)  run buttons "rmmod soc_button_array" "modprobe soc_button_array" ;;
	*)        say "unknown test $t" ;;
	esac
done
say "=== done"
grep -a "result" $LOG | tail -n "$(echo $tests | wc -w)"
