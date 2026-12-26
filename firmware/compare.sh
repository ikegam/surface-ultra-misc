#!/bin/bash
# usage: compare.sh BEFORE AFTER     what changed between two snapshot.sh runs
set -u
b=$1 a=$2
echo "== firmware";    diff <(grep -E 'bios_version|bios_date' "$b/dmi.txt") <(grep -E 'bios_version|bios_date' "$a/dmi.txt")
echo "== ESRT (fw_version per entry)"
paste <(grep -E 'entry[0-9]+/fw_version:' "$b/esrt.txt" | sed 's|.*entries/||; s|/fw_version:| |') <(grep -E 'entry[0-9]+/fw_version:' "$a/esrt.txt" | sed 's|.*fw_version:||') | awk '$2 != $3 {print "  " $1 ": " $2 " -> " $3}'
echo "== ACPI tables"
diff <(ls "$b/acpi-tables") <(ls "$a/acpi-tables") | sed -n 's/^</  removed/p; s/^>/  new/p'
for t in $(ls "$a/acpi-tables"); do [ -f "$b/acpi-tables/$t" ] && ! cmp -s "$b/acpi-tables/$t" "$a/acpi-tables/$t" && echo "  changed $t"; done
echo "== Secure Boot";  cat "$a/secureboot.txt"
echo "(disassembled DSDT/SSDT are in */dsl/ for a closer diff)"
