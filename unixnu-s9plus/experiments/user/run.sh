#!/bin/bash
# One long boot of the everyday entry, hands-off: timed-run.sh on ENTRY (default xnu-ios27-user) with long.sh alongside, then
# dev-ssh.sh --end. once.sh waits up to WAIT s for Lineage (default 5400), since this entry has no s9wdog limit.
#   experiments/user/run.sh <run name> [entry]
set -uo pipefail
S=$(cd "$(dirname "$0")/../.." && pwd); NAME=${1:?name}; ENTRY=${2:-xnu-ios27-user}
cd "$S"
CR=${CODE_RANGES:-$S/out/gpu-24B156-0068/S9CodeRanges-24B156-gpu-0068.bin}
echo "$(date +%T) $NAME: start ($ENTRY)"
WAIT=${WAIT:-5400} ENTRY=$ENTRY KEEP=1 CLEAN=0 CODE_RANGES=$CR USB=1 ./timed-run.sh "$NAME" > "out/logs/$NAME.run.txt" 2>&1 &
run=$!
( ./experiments/user/long.sh "$NAME" > "out/logs/$NAME.longwatch.txt" 2>&1; ./dev-ssh.sh --end >> "out/logs/$NAME.longwatch.txt" 2>&1 ) &
w=$!
wait "$run"
if kill -0 "$w" 2>/dev/null; then
  reap() { local c; for c in $(pgrep -P "$1"); do reap "$c"; kill "$c" 2>/dev/null; done; }
  reap "$w"; kill "$w" 2>/dev/null; echo "$(date +%T) $NAME: watcher stopped (the boot ended first)"
fi
echo "$(date +%T) $NAME: done; $(tail -2 "out/logs/$NAME.long.txt" 2>/dev/null | tr '\n' ' ')"
