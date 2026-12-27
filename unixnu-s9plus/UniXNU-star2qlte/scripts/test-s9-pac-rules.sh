#!/bin/bash
# Checks that the kernel's C rewrite rules (s9-pac-pagein.patch, bsd/kern/s9_pac_pagein.c) give the same words as
# scripts/s9_pac_rules.py: every rule's encoding space sampled at random, plus random words.
#   scripts/test-s9-pac-rules.sh [samples per rule] [seed]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
patch=${S9_PAGEIN_PATCH:-$here/../profiles/os/ios-27.2.1-24B156/patches/xnu/s9-pac-pagein.patch}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 -I - "$patch" "$work/s9_pac_pagein.c" <<'EOF'
import sys
out, on = [], False
for l in open(sys.argv[1]).read().split('\n'):
    if l.startswith('+++ '):
        on = l.endswith('/bsd/kern/s9_pac_pagein.c')
        continue
    if on and l.startswith('diff --git'):
        break
    if on and l.startswith('+'):
        out.append(l[1:])
if not out:
    raise SystemExit('s9_pac_pagein.c not found in ' + sys.argv[1])
open(sys.argv[2], 'w').write('\n'.join(out) + '\n')
EOF
clang -O1 -Wall -DS9_PAC_PAGEIN_HOST -o "$work/rules" "$work/s9_pac_pagein.c"
python3 -I - "$here" "$work/rules" "${1:-50000}" "${2:-21}" <<'EOF'
import random, subprocess, sys
sys.path.insert(0, sys.argv[1])
import s9_pac_rules as rules
n, rng = int(sys.argv[3]), random.Random(int(sys.argv[4]))
words = [rng.getrandbits(32) for _ in range(n)]
for _, mask, value in rules.MATCH:
    words += [value | (rng.getrandbits(32) & ~mask & 0xFFFFFFFF) for _ in range(n)]
out = subprocess.run([sys.argv[2]], input=''.join(f'{w:08x}\n' for w in words), capture_output=True, text=True, check=True).stdout.split()
bad = 0
changed = 0
for w, c in zip(words, out):
    p = rules.rewrite(w)
    py = '-' if p is None else f'{p:08x}'
    changed += py != '-'
    if py != c:
        bad += 1
        if bad <= 10:
            print(f'{w:08x}: python {py}, C {c}')
print(f'{len(words)} words, {changed} rewritten; {bad} differ')
sys.exit(bad != 0 or len(out) != len(words))
EOF
