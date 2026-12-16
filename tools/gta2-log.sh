#!/usr/bin/env bash
# GTA2 under joyride with its logs on, for finding how the game works:
# ~/joyride-gta2-log/<date-time>/ gets game.glog (JOYRIDE_GTA2_LOG: a
# record a game step, src/platform/pad_gta2.c) and game.txt (what joyride
# and the game print, with a line a second of steps, frames and timings).
#
#   tools/gta2-log.sh [GTA2 folder]
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
gta2="${1:-$HOME/.local/share/Steam/steamapps/common/Grand Theft Auto 2}"
if [ ! -f "$gta2/gta2.exe" ]; then
    echo "no gta2.exe in: $gta2" >&2
    echo "usage: tools/gta2-log.sh [GTA2 folder]" >&2
    exit 1
fi
out="$HOME/joyride-gta2-log/$(date +%Y%m%d-%H%M%S)"
mkdir -p "$out"
echo "logging to $out"
JOYRIDE_GTA2_PERF=1 JOYRIDE_GTA2_LOG="$out/game.glog" "$root/build-gta2/joyride" "$gta2" 2>&1 | tee "$out/game.txt" | tail -n 5 || true
ls -la "$out"
