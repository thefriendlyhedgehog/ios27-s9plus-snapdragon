#!/bin/bash
# Copy staged GPU bundle NEW to #30 (copy-boot.sh), build the payload that trusts it, then run SCRIPT (default pages.sh) as run NAME.
#   probe.sh OLD NEW NAME [SCRIPT]
set -uo pipefail
cd "$(dirname "$0")/../.."; OLD=$1 NEW=$2 N=$3 SCRIPT=${4:-experiments/icons/pages.sh}; . ./serial.sh; A=$ANDROID_SERIAL; G=out/gpu-24B156-$NEW
[ "$(adb -s $A shell id -u | tr -d '\r')" = 2000 ] || { echo "phone not ready"; exit 1; }
C=out/logs/m4-ios27-copy${NEW#00}.run.txt; rm -f "$C"
./experiments/gpu0041/copy-boot.sh "$OLD" "$NEW" & copy=$!
# the phone has its payload once it reboots: payload.img can be rebuilt for the new bundle meanwhile
until grep -q "rebooted into UEFI" "$C" 2>/dev/null || ! kill -0 $copy 2>/dev/null; do sleep 2; done
(cd ../UniXNU && nice ./unixnu build payload --os ios-27.2.1-24B156 --trust-cache "../unixnu-s9plus/$G/owner-trust.bundle") > "out/logs/build-payload${NEW#00}.txt" 2>&1; pay=$?
wait $copy; c=$?; echo "payload rc=$pay copy rc=$c"
[ $c = 0 ] && [ $pay = 0 ] || { echo "stopping before the probe"; exit 1; }
SHELL_SCRIPT=$SCRIPT USB=1 ENTRY=xnu-ios27-icondump CLEAN=0 CODE_RANGES=$PWD/$G/S9CodeRanges-24B156-gpu-$NEW.bin ./timed-run.sh "$N" > "out/logs/$N.run.txt" 2>&1
adb -s $A unroot >/dev/null 2>&1; sleep 3; adb -s $A wait-for-device
grep -E "^#|^---" "out/logs/$N.script.txt" | cut -c1-160; echo "uid=$(adb -s $A shell id -u)"; grep -E "back in Lineage|S9Diag|no Lineage" "out/logs/$N.run.txt"
echo "probe finished"
