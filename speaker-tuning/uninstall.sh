#!/usr/bin/env bash
# Remove the speaker filter-chain installed by install.sh.
#   ./uninstall.sh [--no-restart]
set -euo pipefail
cd "$(dirname "$0")"
. ./common.sh

remove_old
rm -f "$DST/$CONF"
[ "${1:-}" = --no-restart ] || restart_audio
