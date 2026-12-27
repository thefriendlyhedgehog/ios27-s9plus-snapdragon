#!/bin/bash
# Stage the plugin just built (build-adreno-metal-plugin.py --target ios27) as GPU bundle NEW: its tree and trust bundle, its code
# ranges, its pin in the profile after OLD's, and the CODE_RANGES defaults of the everyday scripts.   stage.sh OLD NEW
# TRUST= is the bundle it extends: gps2's by default, the newest, which also admits s9gps, s9loc and the bundles before it.
# Needs the IPSW's os/mnt and systemos/mnt mounted (they unmount on a Mac restart).
set -euo pipefail
cd "$(dirname "$0")/../.."; OLD=$1 NEW=$2
I=${I:-../iOS27-IPSW/24B156} G=out/gpu-24B156-$NEW
[ -d "$I/os/mnt/System" ] && [ -d "$I/systemos/mnt/System" ] || { echo "mount the IPSW images first"; exit 1; }
[ ! -e "$G" ] || { echo "$G exists"; exit 1; }
OS_ROOT=$I/os/mnt python3 UniXNU-star2qlte/scripts/build-gpu-plugin-ios.py "${TRUST:-out/gps2-24B156/owner-trust.bundle}" "$G" | tail -1
python3 -I UniXNU-star2qlte/scripts/s9-code-ranges.py --output "$G/S9CodeRanges-24B156-gpu-$NEW.bin" --report "$G/code-ranges.json" \
	"$I/os/mnt" "$I/systemos/mnt" out/devtools-24B156/root "$G/root" > /dev/null
python3 -I - "$OLD" "$NEW" <<'P'
import hashlib, json, re, sys
old, new = sys.argv[1:]
n = len(json.load(open(f'out/gpu-24B156-{new}/code-ranges.json'))['files'])
assert n == 3823, f'{n} files in the code ranges, not 3823 (are the images mounted?)'
h = [hashlib.sha256(open(f'out/gpu-24B156-{x}/owner-trust.bundle', 'rb').read()).hexdigest() for x in (old, new)]
p = 'UniXNU-star2qlte/profiles/os/ios-27.2.1-24B156/profile.toml'; s = open(p).read()
assert s.count(h[0]) == 1 and h[1] not in s
open(p, 'w').write(s.replace(f'"{h[0]}"', f'"{h[0]}",\n                        "{h[1]}"'))
for p in ('experiments/user/run.sh', 'experiments/scroll/run.sh'):
    s = open(p).read(); assert f'gpu-{old}.bin' in s
    open(p, 'w').write(s.replace(f'gpu-24B156-{old}/S9CodeRanges-24B156-gpu-{old}.bin', f'gpu-24B156-{new}/S9CodeRanges-24B156-gpu-{new}.bin'))
print(f'{new}: {n} files, pinned {h[1][:12]}')
P
