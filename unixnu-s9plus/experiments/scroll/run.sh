#!/bin/bash
# One scroll boot, hands-off (TRACE=1: fetch the render server's frames.trace, diag=1 entries, before the end): timed-run.sh on ENTRY with scroll.sh alongside, then dev-ssh.sh --end. A boot that locks up comes back to
# Lineage through the watchdog; the watcher is then stopped by its own process tree.
#   experiments/scroll/run.sh <run name> [entry]      entry: xnu-ios27-daily-gpu (fb-bgra=1, the default) or xnu-ios27-daily-gpu-nobgra
# SHADERS=1 with xnu-ios27-shaderdump: fetch the render server's long shaders (<run>.shaders.tar) and delete them on the phone.
# CODE_RANGES defaults to the newest staged bundle's manifest (stage.sh sets it).
set -uo pipefail
S=$(cd "$(dirname "$0")/../.." && pwd); NAME=${1:?name}; ENTRY=${2:-xnu-ios27-daily-gpu}
cd "$S"
CR=${CODE_RANGES:-$S/out/gpu-24B156-0068/S9CodeRanges-24B156-gpu-0068.bin}
echo "$(date +%T) $NAME: start ($ENTRY)"
ENTRY=$ENTRY KEEP=1 CLEAN=0 CODE_RANGES=$CR USB=1 ./timed-run.sh "$NAME" > "out/logs/$NAME.run.txt" 2>&1 &
run=$!
( ./experiments/scroll/scroll.sh "$NAME" > "out/logs/$NAME.scrollwatch.txt" 2>&1; [ -z "${TRACE:-}" ] || ./dev-ssh.sh 'cat /private/var/mobile/Library/Caches/com.apple.backboardd/m2v/frames.trace || cat /private/var/root/Library/Caches/com.apple.backboardd/m2v/frames.trace' > "out/logs/$NAME.frames.trace" 2>>"out/logs/$NAME.scrollwatch.txt"
  [ -z "${SHADERS:-}" ] || ./dev-ssh.sh 'cd /private/var/mobile/Library/Caches/com.apple.backboardd/m2v && tar cf - shaders && rm -rf shaders' > "out/logs/$NAME.shaders.tar" 2>>"out/logs/$NAME.scrollwatch.txt"
  ./dev-ssh.sh --end >> "out/logs/$NAME.scrollwatch.txt" 2>&1 ) &
w=$!
wait "$run"
if kill -0 "$w" 2>/dev/null; then
  reap() { local c; for c in $(pgrep -P "$1"); do reap "$c"; kill "$c" 2>/dev/null; done; }
  reap "$w"; kill "$w" 2>/dev/null; echo "$(date +%T) $NAME: watcher stopped (the boot ended first)"
fi
echo "$(date +%T) $NAME: done; $(grep -aE '^s9direct: [0-9]+ s: flips' "out/logs/$NAME.klog.txt" 2>/dev/null | tail -1)"
