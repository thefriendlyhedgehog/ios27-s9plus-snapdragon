#!/bin/bash
# swipe.sh OUT.txt [ROUNDS]: where in a home screen page swipe the frames are missing. From the first page, per round: to Today (the widgets) and back, to
# the second page and back. Per swipe (200 ms of finger): the frames' times in ms after the finger lands, the gaps over 60 ms marked. Appends to OUT.
set -uo pipefail
cd "$(dirname "$0")/../.." || exit 1
OUT=${1:?out}; N=${2:-3}
./dev-ssh.sh "B=/private/var/s9dev/bin; \$B/s9hid menu > /dev/null; sleep 1.5; \$B/s9sysctl -w debug.s9touch=50995040 > /dev/null; sleep 3
one() { M=\$(\$B/s9frames mark); echo \"now \$1 \$(\$B/s9sysctl -r debug.s9swapring | head -c 32 | tail -c 8 | od -An -tu8)\"
  \$B/s9hid swipe \$2 0.5 \$3 0.5 200 > /dev/null; sleep 1.6; \$B/s9frames since \$M -r | grep ' latched ' | head -120; }
for i in \$(seq $N); do one to-today 0.2 0.8; one from-today 0.8 0.2; one to-page2 0.8 0.2; one from-page2 0.2 0.8; done; \$B/s9hid menu > /dev/null" | python3 -c "
import sys
rows = []
for l in sys.stdin:
    w = l.split()
    if w[:1] == ['now']: rows.append((w[1], int(w[2]), []))
    elif len(w) > 1 and w[1] == 'latched' and rows: rows[-1][2].append(int(w[0]))
for n, t0, f in rows:
    t = [(x - t0) / 1000 for x in f if x > t0]; s, p = '', 0
    for x in t:
        s += (' <%d>' % (x - p) if x - p > 60 else '') + ' %d' % x; p = x
    print('%-10s %2d frames:%s' % (n, len(t), s))" | tee -a "$OUT"
