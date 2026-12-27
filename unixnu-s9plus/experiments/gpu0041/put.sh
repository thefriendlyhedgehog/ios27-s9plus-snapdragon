#!/bin/bash
# Copy GPU bundle 0041 (out/gpu-24B156-0041/root: NativeAdrenoMetal.bundle with bridge patch 0041's switches, adrenoprobed) into
# /private/var/ngpu on #30 over the dev shell. Approved by the user 2026-12-16 ("Yes, copy it"); any other #30 write needs its own yes.
# Run it inside a UniXNU boot, then end that boot (dev-ssh.sh --end): the running payload's trust cache may not hold the new
# CDHashes. From then on boot only payloads built with out/gpu-24B156-0041/owner-trust.bundle and CODE_RANGES=
# out/gpu-24B156-0041/S9CodeRanges-24B156-gpu-0041.bin. Rolling back: the same with G=out/gpu-24B156/root (bundle 2dc837ff).
# Files are staged under .new on the same volume and renamed over the old ones; then read back and compared with the Mac's.
set -euo pipefail
cd "$(dirname "$0")/../.."
G=${G:-out/gpu-24B156-0041/root}
SSH=./dev-ssh.sh
export COPYFILE_DISABLE=1
GFILES=$(cd $G && find . -type f | sed 's|^\./||' | sort)
echo "before:"; $SSH 'cd /private/var/ngpu && find . -type f -exec ls -ln {} +'
tar -C $G --uid 0 --gid 0 --no-mac-metadata -cf - $GFILES |
	$SSH 'set -e; rm -rf /private/var/ngpu/.new; mkdir -p /private/var/ngpu/.new; tar -C /private/var/ngpu/.new -xpf -'
$SSH "set -e
cd /private/var/ngpu
for f in $(echo $GFILES); do mkdir -p \$(dirname \$f); mv -f .new/\$f \$f; done
rm -rf .new
sync"
echo "after:"; $SSH 'cd /private/var/ngpu && find . -type f -exec ls -ln {} +'
W=$(mktemp -d)
$SSH 'tar -C /private/var/ngpu -cf - .' | tar -C "$W" -xf - 2>/dev/null
bad=0
for f in $GFILES; do cmp -s "$G/$f" "$W/$f" && echo "same: ngpu/$f" || { echo "DIFFERS: ngpu/$f"; bad=1; }; done
extra=$(cd "$W" && find . -type f | sed 's|^\./||' | sort | comm -23 - <(echo "$GFILES"))
[ -z "$extra" ] || echo "on the phone only (left as is): $extra"
rm -rf "$W"
[ $bad = 0 ] && echo "all copies match the Mac's" || { echo "a copy differs"; exit 1; }
