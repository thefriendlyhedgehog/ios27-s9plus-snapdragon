#!/bin/bash
# KLOG=out/logs/NAME.klog.txt home.sh OUT.txt [ROUNDS]: the home screen's work, hands-off, on the running iOS: the share of a core each program takes on a still
# home screen, then the frames of ROUNDS (3) sets of page swipes (to the widgets' page and back, to the next page and back). Appends to OUT.
# The longest gap of a round is the still screen after a swipe, not a stall (swipe.sh shows each frame, swipe-rest.sh that the page is there).
# Used before and after a change to SpringBoardHome; the first round after a start is slower, so it is marked and not to be compared.
set -uo pipefail
cd "$(dirname "$0")/../.." || exit 1
OUT=${1:?out}; ROUNDS=${2:-3}; B=/private/var/s9dev/bin
sh_() { ./dev-ssh.sh "$@" 2>&1; }
say() { echo "$*" | tee -a "$OUT"; }
sh_ "$B/s9hid menu" > /dev/null; sleep 10
K=${KLOG:?out/logs/<name>.klog.txt}
# (iOS locks a still screen after 30 s: windows of 20 s, with a touch on an empty spot before each. ps shows no times here; the kernel's
# s9cputop lines have each program's share of a core)
say "== $(date +%T) still home screen, 3 x 20 s: % of one core, mean of the kernel's 5 s windows"
N=$(($(wc -l < "$K"))); M=$(sh_ "$B/s9frames mark" | tr -dc 0-9)
for _ in 1 2 3; do sh_ "$B/s9hid tap 0.5 0.66" > /dev/null; sleep 20; done
F=$(sh_ "$B/s9frames since $M")
tail -n +"$N" "$K" | python3 -c "
import re, sys, collections
c, n = collections.Counter(), 0
for l in sys.stdin:
    if not l.startswith('s9cputop:'): continue
    n += 1; c['all'] += float(re.search(r'all (\d+)%', l)[1])
    for name, v in re.findall(r'(\S[^%;]*?) \d+ ([\d.]+)%', l.split(';', 1)[1]): c[name.strip()] += float(v)
print(n, 'windows:', ', '.join('%s %.1f' % (k, v / n) for k, v in c.most_common(10)) if n else 'none')" | tee -a "$OUT"
say "$F"
L="$B/s9hid swipe 0.8 0.5 0.2 0.5 200; sleep 1"; R="$B/s9hid swipe 0.2 0.5 0.8 0.5 200; sleep 1"
for r in $(seq 0 "$ROUNDS"); do
  M=$(sh_ "$B/s9frames mark" | tr -dc 0-9)
  sh_ "$R; $L; $L; $R; $R; $L; $L; $R" > /dev/null
  say "== round $r$([ "$r" = 0 ] && echo ' (warm-up)')"; say "$(sh_ "$B/s9frames since $M")"
done
sh_ "$B/s9hid menu" > /dev/null
