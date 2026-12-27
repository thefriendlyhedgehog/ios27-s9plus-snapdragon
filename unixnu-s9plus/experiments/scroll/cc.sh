#!/bin/bash
# cc.sh OUT.txt [N]: how soon Control Centre answers a pull from the top right corner, N times (6), hands-off, from the home screen of a woken phone.
# Per pull: the first frame on the panel after the touch begins, the frames in the first 0.6 s and the longest gap between them (the kernel's swap
# ring; still home screen: one frame a second with the Clock icon's tick, so a stray tick can now and then stand in for the first frame). Appends to OUT.
set -uo pipefail
cd "$(dirname "$0")/../.." || exit 1
OUT=${1:?out}; N=${2:-6}
echo "== $(date +%T) $N pulls" | tee -a "$OUT"
./dev-ssh.sh "B=/private/var/s9dev/bin; \$B/s9hid menu > /dev/null; sleep 2
for i in \$(seq $N); do
  M=\$(\$B/s9frames mark); echo \"now \$(\$B/s9sysctl -r debug.s9swapring | head -c 32 | tail -c 8 | od -An -tu8)\"
  \$B/s9sysctl -w debug.s9touch=${PULL:-95019545} > /dev/null; sleep 2.5
  \$B/s9frames since \$M -r | grep ' latched ' | head -80; [ -n \"${SHOT:-}\" ] && exit
  \$B/s9hid menu > /dev/null; sleep 2.5
done" | python3 -c "
import sys
now, f, rows = None, [], []
def flush():
    if now is None: return
    t = [(x - now) / 1000 for x in f if x > now]
    a = [x for x in t if x < t[0] + 600] if t else []
    rows.append((t[0] if t else -1, len(a), max([y - x for x, y in zip(a, a[1:])] or [0])))
for l in sys.stdin:
    w = l.split()
    if w[:1] == ['now']: flush(); now, f = int(w[1]), []
    elif len(w) > 1 and w[1] == 'latched': f.append(int(w[0]))
flush()
for r in rows: print('first frame %6.0f ms, then %3d frames in 0.6 s, longest gap %4.0f ms' % r)
s = sorted(r[0] for r in rows[1:]); print('median without the first pull: %.0f ms' % s[len(s) // 2] if s else 'no pulls')" | tee -a "$OUT"
