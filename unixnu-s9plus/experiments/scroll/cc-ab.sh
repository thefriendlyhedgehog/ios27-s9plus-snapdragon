#!/bin/bash
# cc-ab.sh OUT.txt [MODE...]: cc.sh with the plugin's Control Centre part (UniXNU's drivers/AdrenoMetal/ControlCenterKeep.mm) in different modes by turns,
# in one start of iOS (default: on off off on). Each mode ends
# with a picture, OUT-<n>-<mode>.png: look at them, a faster opening that draws less is no gain (cc1). The switch is a file, looked at for every
# opening; at the end it is on. The pictures are of the first page only: its second page names the Wi-Fi network, so never keep one of that.
set -uo pipefail
cd "$(dirname "$0")/../.." || exit 1
OUT=${1:?out}; shift; [ $# -gt 0 ] || set -- on off off on
D=/private/var/s9dev/run B=/private/var/s9dev/bin n=0
trap './dev-ssh.sh "rm -f $D/cc.off"' EXIT
for m in "$@"; do
	n=$((n + 1))
	case $m in on) W="rm -f $D/cc.off" ;; off) W=": > $D/cc.off" ;; *) exit 2 ;; esac
	./dev-ssh.sh "$W; $B/s9hid menu > /dev/null; sleep 1; $B/s9hid tap 0.5 0.66 > /dev/null"
	echo "-- $m" | tee -a "$OUT"; experiments/scroll/cc.sh "$OUT" 7
	./dev-ssh.sh "$B/s9sysctl -w debug.s9touch=95019545 > /dev/null; sleep 2.5"; ./fb-shot.sh "${OUT%.txt}-$n-$m.png" 4
	./dev-ssh.sh "$B/s9hid menu > /dev/null; sleep 2"
done
