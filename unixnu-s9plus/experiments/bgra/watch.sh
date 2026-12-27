#!/bin/bash
# The 8-bit framebuffer run's checks (entry xnu-ios27-daily-gpu, which has fb-bgra=1), hands-off: wait for the dev shell, let the desktop settle, then
# the home screen, Settings and three apps, each with a screenshot, and the display's counters from the run's klog (the s9direct flips:
# frames the display pipes fetched themselves; the plugin's 0x6E4x mark: the QuartzCore branch patch). Usage: experiments/bgra/watch.sh <run name>
set -uo pipefail
S=$(cd "$(dirname "$0")/../.." && pwd); NAME=${1:?name}; L=$S/out/logs; K=$L/$NAME.klog.txt; B=/private/var/s9dev/bin
cd "$S"
until ./dev-ssh.sh true >/dev/null 2>&1; do sleep 10; done
echo "$(date +%T) dev shell up"; sleep 60
shot() { ./fb-shot.sh "$L/$NAME-$1.png" 2>&1 | tail -1; }
./dev-ssh.sh "$B/s9hid menu" >/dev/null 2>&1; sleep 8; shot a
APPS=${APPS:-com.apple.Preferences com.apple.mobilenotes com.apple.Maps com.apple.mobileslideshow}
for app in $APPS; do
  ./dev-ssh.sh "$B/s9open $app" 2>&1 | tail -1; sleep 15; shot "${app##*.}"
  ./dev-ssh.sh "$B/s9hid menu" >/dev/null 2>&1; sleep 5
done
shot z
sleep 70
{ grep -aE "^s9direct: [0-9]+ s|^s9fb: [0-9]+ s: stage|exit: pid [0-9]+ backboardd|exec: pid [0-9]+ backboardd|PUB no device" "$K"
  grep -aoE "s9gpu: metal [0-9]+ s: report.{0,120}" "$K" | tail -3; grep -aE "s9gpu: metal [0-9]+ s: marks" "$K" | head -3; } > "$L/$NAME.bgra.txt"
echo "$(date +%T) done; summary in $L/$NAME.bgra.txt"
