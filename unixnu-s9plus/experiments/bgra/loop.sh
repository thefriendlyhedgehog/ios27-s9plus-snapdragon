#!/bin/bash
# Several fb-bgra boots in a row, hands-off: each is timed-run.sh on ENTRY (default xnu-ios27-daily-gpu) with watch.sh going
# through APPS (default: 20 apps, twice), then dev-ssh.sh --end. A boot that locks up comes back to Lineage through the
# watchdog by itself; the next one starts only once timed-run.sh is done.
#   experiments/bgra/loop.sh <prefix> <first> <last>     e.g. loop.sh m4-ios27-bgra 4 8  ->  m4-ios27-bgra4 … bgra8
# CODE_RANGES= picks the PAC manifest (default the csfix one, for gpu bundle 2dc837ff on #30); AFTER='cmd' runs after watch.sh, before --end, on a boot that got that far
# (its output goes to the watch log).
# Don't edit this script, watch.sh or timed-run.sh while it runs.
set -uo pipefail
S=$(cd "$(dirname "$0")/../.." && pwd); P=${1:?prefix}; A=${2:?first}; Z=${3:?last}
cd "$S"
ONE="com.apple.Preferences com.apple.mobilenotes com.apple.Maps com.apple.mobileslideshow com.apple.mobilecal com.apple.mobilesafari
 com.apple.weather com.apple.reminders com.apple.Health com.apple.MobileSMS com.apple.mobilemail com.apple.mobiletimer
 com.apple.calculator com.apple.camera com.apple.Music com.apple.AppStore com.apple.Passbook com.apple.MobileAddressBook
 com.apple.findmy com.apple.tips"
export APPS=${APPS:-$(echo $ONE $ONE)}
export ENTRY=${ENTRY:-xnu-ios27-daily-gpu}
CR=${CODE_RANGES:-$S/out/gpu-24B156/S9CodeRanges-24B156-gpu-csfix.bin}; AFTER=${AFTER:-true}
for n in $(seq "$A" "$Z"); do
  name=$P$n
  echo "$(date +%T) $name: start ($ENTRY)"
  KEEP=1 CLEAN=0 CODE_RANGES=$CR USB=1 ./timed-run.sh "$name" > "out/logs/$name.run.txt" 2>&1 &
  run=$!
  ( ./experiments/bgra/watch.sh "$name" > "out/logs/$name.watch.txt" 2>&1; eval "$AFTER" >> "out/logs/$name.watch.txt" 2>&1; ./dev-ssh.sh --end >> "out/logs/$name.watch.txt" 2>&1 ) &
  w=$!
  wait "$run"
  # a lockup leaves watch.sh in its dev-shell wait loop: stop it (and only it, by its own tree)
  if kill -0 "$w" 2>/dev/null; then
    reap() { local c; for c in $(pgrep -P "$1"); do reap "$c"; kill "$c" 2>/dev/null; done; }
    reap "$w"; kill "$w" 2>/dev/null; echo "$(date +%T) $name: watcher stopped (the boot ended first)"
  fi
  echo "$(date +%T) $name: done; $(grep -aE '^s9direct: [0-9]+ s: flips' "out/logs/$name.klog.txt" 2>/dev/null | tail -1)"
  echo "  last klog line: $(tail -1 "out/logs/$name.klog.txt" 2>/dev/null | cut -c1-160)"
  sleep 20
done
