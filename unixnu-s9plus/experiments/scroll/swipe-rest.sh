#!/bin/bash
# swipe-rest.sh [ROUNDS]: is the page there when the frames of a swipe stop? The panel is read in the pause after a swipe (about 0.8 s after the finger lands) and
# again 2 s later; prints the share of pixels that differ and where (in the 1/8 picture). Reads only; the pictures are not kept.
set -uo pipefail
cd "$(dirname "$0")/../.." || exit 1
D=/private/var/s9dev/run B=/private/var/s9dev/bin T=$(mktemp -d); trap 'rm -rf "$T"; ./dev-ssh.sh "rm -f $D/sw.*; $B/s9hid menu > /dev/null"' EXIT
./dev-ssh.sh "B=$B; \$B/s9hid menu > /dev/null; sleep 1.5; \$B/s9sysctl -w debug.s9touch=50995040 > /dev/null; sleep 3
for i in \$(seq ${1:-3}); do for s in 'to-page2 0.8 0.2' 'from-page2 0.2 0.8'; do set -- \$s
 \$B/s9hid swipe \$2 0.5 \$3 0.5 200 > /dev/null; sleep ${WAIT:-0.45}; \$B/s9shot -s 8 > $D/sw.\$i.\$1.a; sleep 2; \$B/s9shot -s 8 > $D/sw.\$i.\$1.b; done; done"
./dev-ssh.sh "cd $D && tar cf - sw.*" | tar xf - -C "$T"
python3 - "$T" <<'P'
import glob, sys
def rd(p):
    d = open(p, 'rb').read(); n = d.index(b'\n'); h = d[:n].split(); return int(h[1]), int(h[2]), int(h[4]), d[n + 1:]
for a in sorted(glob.glob(sys.argv[1] + '/sw.*.a')):
    w, h, fa, x = rd(a); _, _, fb, y = rd(a[:-1] + 'b')
    # more than 24 of 255 in any colour
    c = [i for i in range(w * h) if any(abs(x[4 * i + k] - y[4 * i + k]) > 24 for k in range(3))]
    box = (min(i % w for i in c), min(i // w for i in c), max(i % w for i in c), max(i // w for i in c)) if c else '-'
    print(a.split('/')[-1][3:-2], 'frames', fa, fb, 'differ %.2f %%' % (100 * len(c) / w / h), 'box', box)
P
