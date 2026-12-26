#!/bin/bash
# usage: sudo snapshot.sh DIR    collect firmware/ACPI state into DIR (e.g. ~/fw/before, ~/fw/after)
set -u
out=${1:?usage: sudo snapshot.sh DIR}; mkdir -p "$out"; out=$(cd "$out" && pwd)
owner=${SUDO_USER:-$(id -un)}; owner="$owner:$(id -gn "$owner")"
mkdir -p "$out/acpi-tables" "$out/dsl"
cd "$out"
for f in bios_version bios_date bios_vendor product_name product_sku product_version board_version ec_firmware_release bios_release; do
	echo "$f=$(cat /sys/class/dmi/id/$f 2>/dev/null)"; done > dmi.txt
cat /proc/cmdline > cmdline.txt; uname -a > kernel.txt
grep -r . /sys/firmware/efi/esrt/entries/*/ 2>/dev/null > esrt.txt
efibootmgr -v > efibootmgr.txt 2>&1
for v in SecureBoot SetupMode; do
	f=$(ls /sys/firmware/efi/efivars/$v-* 2>/dev/null | head -1)
	echo "$v=$( [ -n "$f" ] && od -An -tu1 -j4 -N1 "$f" | tr -d ' ')"; done > secureboot.txt
acpidump > acpidump.txt 2>&1
cp -a /sys/firmware/acpi/tables/. acpi-tables/ 2>/dev/null
for d in /sys/bus/acpi/devices/*; do echo "$(basename $d) $(cat $d/hid 2>/dev/null) $(cat $d/status 2>/dev/null)"; done > acpi-status.txt
dmesg > dmesg-current.txt 2>&1
lsmod > lsmod.txt; lspci -nn > lspci.txt 2>&1
nvidia-smi -q > nvidia-smi.txt 2>&1
pacman -Q > pacman-Q.txt
cat /sys/class/power_supply/BAT1/uevent > battery.txt 2>/dev/null
dkms status > dkms.txt 2>&1
(cd dsl && for t in ../acpi-tables/DSDT ../acpi-tables/SSDT*; do
	[ -f "$t" ] || continue; b=$(basename $t); cp "$t" "$b.dat"; iasl -d "$b.dat" >/dev/null 2>&1; done)
chown -R "$owner" "$out"
echo "saved to $out: $(ls acpi-tables | wc -l) tables, $(ls dsl/*.dsl 2>/dev/null | wc -l) disassembled"
grep -E "bios_version|bios_date|ec_firmware" dmi.txt; cat secureboot.txt
