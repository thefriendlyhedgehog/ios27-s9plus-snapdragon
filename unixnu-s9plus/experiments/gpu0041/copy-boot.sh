#!/bin/bash
# One boot that copies GPU bundle NEW (e.g. 0063) to /private/var/ngpu on #30 with put.sh, from a payload that still trusts OLD's
# code ranges, then ends itself (the user's standing yes for GPU bundle copies, 2026-12-18).   copy-boot.sh OLD NEW
set -uo pipefail
cd "$(dirname "$0")/../.."; OLD=$1 NEW=$2 N=m4-ios27-copy${2#00}
. ./serial.sh
G=out/gpu-24B156-$NEW/root; [ -d "$G" ] || { echo "no $G"; exit 1; }
PAIR=0 ENTRY=xnu-ios27-user KEEP=1 CLEAN=0 CODE_RANGES=$PWD/out/gpu-24B156-$OLD/S9CodeRanges-24B156-gpu-$OLD.bin USB=1 ./timed-run.sh "$N" > "out/logs/$N.run.txt" 2>&1 &
run=$!
until grep -q "rebooted into UEFI" "out/logs/$N.run.txt" 2>/dev/null || ! kill -0 $run 2>/dev/null; do sleep 2; done
ok=1
if kill -0 $run 2>/dev/null && WAIT=900 ./dev-ssh.sh true; then
	G=$G ./experiments/gpu0041/put.sh > "out/logs/$N.put.txt" 2>&1 && ok=0
	tail -1 "out/logs/$N.put.txt"
	./dev-ssh.sh --end
fi
wait $run
adb -s $ANDROID_SERIAL unroot >/dev/null 2>&1; sleep 3; adb -s $ANDROID_SERIAL wait-for-device
echo "uid=$(adb -s $ANDROID_SERIAL shell id -u)"; grep -E "back in Lineage|S9Diag" "out/logs/$N.run.txt"
exit $ok
