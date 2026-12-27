#!/bin/bash
# Checks the FJCVTZS/FCMLA/FCADD emulator of s9-undef-emulate.patch against this Mac's own instructions (Apple silicon
# has FEAT_JSCVT and FEAT_FCMA). Takes the new file out of the patch, builds test-s9-undef-emulate.c around it, runs it.
#   scripts/test-s9-undef-emulate.sh [iterations] [seed]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
patch=${S9_UNDEF_PATCH:-$here/../profiles/os/ios-27.2.1-24B156/patches/xnu/s9-undef-emulate.patch}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 -I - "$patch" "$work/s9_undef_emulate.c" <<'EOF'
import sys
lines, out, on = open(sys.argv[1]).read().split('\n'), [], False
for l in lines:
    if l.startswith('+++ '):
        on = l.endswith('/osfmk/arm64/s9_undef_emulate.c')
        continue
    if on and l.startswith('diff --git'):
        break
    if on and l.startswith('+'):
        out.append(l[1:])
if not out:
    raise SystemExit('s9_undef_emulate.c not found in ' + sys.argv[1])
open(sys.argv[2], 'w').write('\n'.join(out) + '\n')
EOF
clang -O1 -Wall -Wno-unused-function -DS9_EMULATE_SOURCE="\"$work/s9_undef_emulate.c\"" \
  -o "$work/test" "$here/test-s9-undef-emulate.c"
"$work/test" "${1:-200000}" "${2:-0x5339555345}"
