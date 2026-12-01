#!/bin/bash
# Remove the DKMS rt721-sdca and go back to the kernel's own module.
#   sudo ./uninstall.sh
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
for v in 7.4rc1 7.4-rc1; do dkms remove n1x-rt721-sdca/$v --all 2>/dev/null; rm -rf /usr/src/n1x-rt721-sdca-$v; done
depmod -a
"$here/reload.sh"
