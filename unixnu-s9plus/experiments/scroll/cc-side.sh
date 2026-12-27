#!/bin/bash
# cc-side.sh OUT [TILT]: Control Centre over Calculator with the phone on its side (debug.s9tilt, a made-up position), then upright again, with the plugin's
# Control Centre part (ControlCenterKeep.mm). Pictures OUT-1..5.png: Calculator on its side; Control Centre there twice; upright; on its side once more.
set -uo pipefail
cd "$(dirname "$0")/../.." || exit 1
OUT=${1:?out}; T=${2:-3}; B=/private/var/s9dev/bin; SIDE=${SIDE:-99955595}; UP=95019545
trap './dev-ssh.sh "$B/s9hid menu > /dev/null; $B/s9sysctl -w debug.s9tilt=0 > /dev/null; sleep 1; $B/s9hid menu > /dev/null"' EXIT
w() { ./dev-ssh.sh "$1"; }
w "$B/s9hid menu > /dev/null; sleep 1.5; $B/s9sysctl -w debug.s9touch=50995040 > /dev/null; sleep 3; $B/s9open com.apple.calculator; sleep 4; $B/s9sysctl -w debug.s9tilt=$T > /dev/null; sleep 4"
./fb-shot.sh "$OUT-1.png" 4
n=2
for p in $SIDE $SIDE up $SIDE; do
	[ $p = up ] && { w "$B/s9sysctl -w debug.s9tilt=1 > /dev/null; sleep 4"; q=$UP; } || { w "$B/s9sysctl -w debug.s9tilt=$T > /dev/null; $B/s9open com.apple.calculator > /dev/null; sleep 3"; q=$p; }
	w "$B/s9sysctl -w debug.s9touch=$q > /dev/null; sleep 2.5"; ./fb-shot.sh "$OUT-$n.png" 4; n=$((n + 1))
	w "$B/s9hid menu > /dev/null; sleep 2.5"
done
