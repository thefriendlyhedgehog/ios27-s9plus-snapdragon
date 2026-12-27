#!/bin/bash
# The double-fault run's checks (entry xnu-ios27-daily-gpu-fault2), hands-off: wait for the dev shell, then for each hang test's end in
# the run's klog (klog-watch.sh writes out/logs/<name>.klog.txt), and after each a screenshot; at the end Settings through s9open and
# the home screen, each with a screenshot. Usage: experiments/g5x/watch.sh <run name>
set -uo pipefail
S=$(cd "$(dirname "$0")/../.." && pwd); NAME=${1:?name}; L=$S/out/logs; K=$L/$NAME.klog.txt
cd "$S"
until ./dev-ssh.sh true >/dev/null 2>&1; do sleep 10; done
echo "$(date +%T) dev shell up"
waitfor() { local pat=$1 n=0; until grep -q "$pat" "$K" 2>/dev/null; do sleep 10; n=$((n+1)); [ $n -gt 120 ] && { echo "$(date +%T) gave up on: $pat"; return 1; }; done; echo "$(date +%T) seen: $pat"; }
shot() { ./fb-shot.sh "$L/$NAME-$1.png" 2>&1 | tail -1; }
# WAKE=1: the Home key right after each fault, so backboardd draws (and finds its table lost) before the next fault
wake() { [ "${WAKE:-0}" = 1 ] && ./dev-ssh.sh "/private/var/s9dev/bin/s9hid menu" >/dev/null 2>&1; return 0; }
waitfor "hang test: 1\?[0-9]* of 4 checks\|hang test: -\?[0-9] of 4 checks"; wake; sleep 45; wake; shot a
waitfor "hang test: second:"; wake; sleep 60; wake; shot b
./dev-ssh.sh "/private/var/s9dev/bin/s9hid menu; sleep 2; /private/var/s9dev/bin/s9open com.apple.Preferences" 2>&1 | tail -2
sleep 20; shot c
./dev-ssh.sh "/private/var/s9dev/bin/s9hid menu" >/dev/null 2>&1; sleep 10; shot d
grep -E "hang test|restart [0-9]|recovery stopped|mount failures|tables lost|faults seen latched|audits put off|exit: pid [0-9]+ backboardd|exec: pid [0-9]+ backboardd|PUB no device" "$K" > "$L/$NAME.g5x.txt"
echo "$(date +%T) done; summary in $L/$NAME.g5x.txt"
