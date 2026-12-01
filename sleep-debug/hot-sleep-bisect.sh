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
[ -r $P/fires ] || { P=/dev/null; echo ">>> n1x_wake_timer is not loaded: press a key about 25 s after the screen goes dark <<<"; }
LOG=/var/log/n1x-hot-sleep-bisect.log
SECS=20
AMP=/usr/local/sbin/surface-ultra-amp-recover
NVME=/sys/class/nvme/nvme0/power/pm_qos_latency_tolerance_us
period=$(cat $P/period 2>/dev/null)
flag=/run/n1x-wake-timer.stay-awake
trap '[ $P = /dev/null ] || { echo 0 > $P/seconds; echo "$period" > $P/period; }; rm -f $flag' EXIT
touch $flag
[ $P = /dev/null ] || echo 0 > $P/period

s2snap() { for c in /sys/devices/system/cpu/cpu[0-9]*; do echo "${c##*/} $(cat "$c"/cpuidle/state*/s2idle/usage 2>/dev/null | awk '{s += $1} END {print s + 0}')"; done | sort; }
# firmware counters (SPM SYSRAM, the _LPI counter registers): usage of DRIPS and the package states
drips() { python3 -I -c 'import mmap,os,struct
m=mmap.mmap(os.open("/dev/mem",os.O_RDONLY|os.O_SYNC),4096,mmap.MAP_SHARED,mmap.PROT_READ,offset=0x12F000)
print(" ".join("%d %d" % struct.unpack_from("<QQ",m,o) for o in (0x1A0,0x180,0x190)))' 2>/dev/null; }
link() {  # link <pci device> <0|1>: ASPM L1 and PCI-PM L1.1/L1.2 on its link
	for a in l1_aspm l1_1_pcipm l1_2_pcipm; do echo "$2" > /sys/bus/pci/devices/$1/link/$a; done
}
# function trace of the tick/clock event/timekeeping code around s2idle, for the "trace" test
TR=/sys/kernel/tracing/instances/n1xbisect
TOUT=/var/log/n1x-hot-sleep-trace.txt
trace_on() {
	mkdir -p $TR || return
	echo 0 > $TR/tracing_on; echo nop > $TR/current_tracer; echo 8192 > $TR/buffer_size_kb
	echo 0 > $TR/options/overwrite    # keep the oldest events: the sleep, not what follows it
	: > $TR/set_ftrace_filter
	for p in tick_freeze tick_unfreeze timekeeping_suspend timekeeping_resume 'clockevents_*' 'tick_suspend*' \
		'tick_resume*' 'tick_broadcast*' 'tick_program_event' 'arch_timer_*' 'erratum_*next_event*' cpu_pm_enter cpu_pm_exit \
		'psci_*suspend*' 'acpi_idle_lpi_enter' 'hrtimer_interrupt' 's2idle_*' 'cpuidle_enter_s2idle' 'sched_clock_suspend' 'kvm_timer_*' 'kvm_arch_timer*'; do
		echo "$p" >> $TR/set_ftrace_filter 2>/dev/null
	done
	echo function > $TR/current_tracer
	for e in irq/irq_handler_entry timer/hrtimer_expire_entry timer/hrtimer_start power/cpu_idle power/suspend_resume; do echo 1 > $TR/events/$e/enable; done
	echo > $TR/trace; echo 1 > $TR/tracing_on
} 2>/dev/null
trace_off() {
	echo 0 > $TR/tracing_on
	c=$(s2snap | join /run/n1x-bisect-pre - | awk '{d = $3 - $2; if (d > m) { m = d; c = $1 }} END {print c}')
	{ echo "# $(date '+%F %T') cycling CPU $c; filter: $(tr '\n' ' ' < $TR/set_ftrace_filter | cut -c1-600)"
	  awk '/tick_freeze/ {f = 1} f' $TR/per_cpu/$c/trace | head -n 4000; } > $TOUT
	echo nop > $TR/current_tracer; echo > $TR/trace
	echo "trace of $c saved to $TOUT"
} 2>/dev/null
unbind() { d=$1; shift; for x; do [ -e /sys/bus/platform/drivers/$d/$x ] && echo $x > /sys/bus/platform/drivers/$d/unbind; done; }   # unbind <driver> <device>...
rebind() { d=$1; shift; for x; do [ -e /sys/bus/platform/drivers/$d/$x ] || echo $x > /sys/bus/platform/drivers/$d/bind; done; }
# SPM SYSRAM pages (firmware sleep telemetry) before and after a sleep; print the words that changed
sram() { python3 -I -c 'import mmap,os,sys
f=os.open("/dev/mem",os.O_RDONLY|os.O_SYNC)
open(sys.argv[1],"wb").write(b"".join(mmap.mmap(f,4096,mmap.MAP_SHARED,mmap.PROT_READ,offset=o)[:] for o in (0x12F000,0x130000)))' "$1"; }
sramdiff() { python3 -I -c 'import struct
a=open("/run/n1x-sram-pre","rb").read(); b=open("/run/n1x-sram-post","rb").read()
for i in range(0,len(a),4):
    x,y=struct.unpack_from("<I",a,i)[0],struct.unpack_from("<I",b,i)[0]
    if x!=y: print("sram 0x%06x: %08x -> %08x (%+d)" % (0x12F000+i,x,y,y-x))'; }
# keyboard, touchpad and power button as wake sources (the devices of ../suspend/surface-ultra-lid-wakeup)
wakeup() { for d in ${W:-/sys/bus/i2c/devices/i2c-MSHW0794:00 /sys/bus/i2c/devices/i2c-MSHW0734:00 /sys/bus/platform/devices/MSHW0040:00}; do echo "$1" > $d/power/wakeup; done; }
say() { echo "$(date '+%F %T') $*" | tee -a $LOG; }

# one 20 s suspend; prints the s2idle entries of the busiest CPU
cycle() {
	local before start
	before=$(cat /sys/power/suspend_stats/success)
	s2snap > /run/n1x-bisect-pre
	start=$(date +%s)
	[ $P = /dev/null ] || echo $SECS > $P/seconds
	systemctl suspend
	while [ "$(cat /sys/power/suspend_stats/success)" = "$before" ]; do
		sleep 1
		[ $(( $(date +%s) - start )) -gt 120 ] && { echo "no-suspend"; return; }
	done
	[ -d $TR ] && echo 0 > $TR/tracing_on 2>/dev/null
	sleep 5
	s2snap | join /run/n1x-bisect-pre - | awk '{d = $3 - $2; if (d > m) m = d} END {print m + 0}'
}

run() {  # run <name> <setup command> <restore command>
	say "test $1: setup"
	eval "$2" >> $LOG 2>&1
	sleep 2
	d0=$(drips)
	n=$(cycle)
	d1=$(drips)
	eval "$3" >> $LOG 2>&1
	sleep 3
	if [ "$n" = no-suspend ]; then v="did not suspend"; elif [ "$n" -le 4 ]; then v="GOOD"; else v="hot"; fi
	fw=$(echo "$d0 $d1" | awk '{printf "DRIPS %d entries %.1f s, PGKSL %d, PGKLL %d", $8-$2, ($7-$1)/1e6, $10-$4, $12-$6}')
	say "result $1: $n s2idle entries in ${SECS} s -> $v   [firmware: $fw]"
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
	sram)     run sram "sram /run/n1x-sram-pre" "sram /run/n1x-sram-post; sramdiff" ;;
	trace)    run trace trace_on trace_off ;;
	nowake)   run nowake "wakeup disabled" "wakeup enabled" ;;   # what the lid hook does for a lid-closed suspend
	nokbd)    run nokbd "W=/sys/bus/i2c/devices/i2c-MSHW0794:00 wakeup disabled" "W=/sys/bus/i2c/devices/i2c-MSHW0794:00 wakeup enabled" ;;
	notouch)  run notouch "W=/sys/bus/i2c/devices/i2c-MSHW0734:00 wakeup disabled" "W=/sys/bus/i2c/devices/i2c-MSHW0734:00 wakeup enabled" ;;
	nobutton) run nobutton "W=/sys/bus/platform/devices/MSHW0040:00 wakeup disabled" "W=/sys/bus/platform/devices/MSHW0040:00 wakeup enabled" ;;
	sam)      run sam "echo serial0-0 > /sys/bus/serial/drivers/surface_serial_hub/unbind" "echo serial0-0 > /sys/bus/serial/drivers/surface_serial_hub/bind" ;;
	notimer)  echo ">>> this test has no wake timer: press a key about 20 s after the screen goes dark <<<"
	          run notimer "rmmod n1x_wake_timer" "modprobe n1x_wake_timer" ;;
	tb)       run tb "unbind thunderbolt-platform NVDA8100:00 NVDA8100:01 NVDA8100:02" "rebind thunderbolt-platform NVDA8100:00 NVDA8100:01 NVDA8100:02" ;;
	audio)    run audio "unbind mtk_sdw_mc mtk_sdw_mc; unbind mtk-soundwire NVDA9100:00" "rebind mtk-soundwire NVDA9100:00; sleep 3; rebind mtk_sdw_mc mtk_sdw_mc; sleep 6" ;;
	hda)      run hda "unbind snd_hda_acpi NVDA2014:00" "rebind snd_hda_acpi NVDA2014:00" ;;
	nvme-off) run nvme-off "echo 0 > /sys/bus/pci/devices/0002:01:00.0/link/l1_aspm" "echo 1 > /sys/bus/pci/devices/0002:01:00.0/link/l1_aspm" ;;  # no ASPM: nvme_suspend() shuts the controller down
	sensors)  run sensors "rmmod n1x_spi_hid" "modprobe n1x-spi-hid" ;;
	backlight) run backlight "systemctl stop n1x-edp-backlight" "systemctl start n1x-edp-backlight" ;;
	wifi-link) run wifi-link "link 0009:01:00.0 1" "link 0009:01:00.0 0" ;;
	sd-link)  run sd-link "link 0006:01:00.0 1" "link 0006:01:00.0 0" ;;
	wifi)     run wifi "modprobe -r mt7925e" "modprobe mt7925e" ;;
	sd)       run sd "modprobe -r rtsx_pci_sdmmc rtsx_pci" "modprobe rtsx_pci" ;;
	camera)   run camera "rmmod surface_ultra_cam; rmmod surface_ccu_boot" "modprobe surface_ccu_boot; modprobe surface_ultra_cam" ;;
	*)        say "unknown test $t" ;;
	esac
done
say "=== done"
grep -a "result" $LOG | tail -n "$(echo $tests | wc -w)"
