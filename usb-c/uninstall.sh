#!/bin/bash
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "run as root: sudo $0" >&2; exit 1; }
modprobe -r surface_ucsi 2>/dev/null || true
dkms remove n1x-surface-ucsi/1.0 --all 2>/dev/null || true
rm -rf /usr/src/n1x-surface-ucsi-1.0
