#!/bin/bash
# Copy the new tools and GPU plugin into #30 over the dev shell (approved by the user 2026-12-11; any other #30 write needs its own yes):
#   s9hid, s9frames (devtools c2ac1700)  -> /private/var/s9dev/bin
#   out/gpu-24B156/root (gpu bundle 2dc837ff: NativeAdrenoMetal.bundle with the cs-refused Turnip, adrenoprobed) -> /private/var/ngpu
# Run it inside a UniXNU boot, then end that boot (dev-ssh.sh --end): the running payload's trust cache holds the old CDHashes, so
# anything that loads the plugin after the copy would be refused. Boot only a payload built with the 2dc837ff bundle from then on.
# Every file is staged under .new on the same volume first and then renamed over the old one, so processes that have the old files
# mapped keep them. The copies are read back and compared with the Mac's.
set -euo pipefail
cd "$(dirname "$0")/../.."
D=out/devtools-24B156/root G=out/gpu-24B156/root
SSH=./dev-ssh.sh
export COPYFILE_DISABLE=1
GFILES=$(cd $G && find . -type f | sed 's|^\./||' | sort)
echo "before:"; $SSH 'ls -ln /private/var/s9dev/bin/s9hid /private/var/s9dev/bin/s9frames 2>&1; cd /private/var/ngpu && find . -type f -exec ls -ln {} +'
tar -C $D --uid 0 --gid 0 --no-mac-metadata -cf - bin/s9hid bin/s9frames |
	$SSH 'set -e; rm -rf /private/var/s9dev/.new; mkdir -p /private/var/s9dev/.new; tar -C /private/var/s9dev/.new -xpf -'
tar -C $G --uid 0 --gid 0 --no-mac-metadata -cf - $GFILES |
	$SSH 'set -e; rm -rf /private/var/ngpu/.new; mkdir -p /private/var/ngpu/.new; tar -C /private/var/ngpu/.new -xpf -'
# Stage complete: rename into place
$SSH "set -e
for f in bin/s9hid bin/s9frames; do mv -f /private/var/s9dev/.new/\$f /private/var/s9dev/\$f; done
rm -rf /private/var/s9dev/.new
cd /private/var/ngpu
for f in $(echo $GFILES); do mkdir -p \$(dirname \$f); mv -f .new/\$f \$f; done
rm -rf .new
sync"
echo "after:"; $SSH 'ls -ln /private/var/s9dev/bin/s9hid /private/var/s9dev/bin/s9frames; cd /private/var/ngpu && find . -type f -exec ls -ln {} +'
# Read back and compare
W=$(mktemp -d)
$SSH 'tar -C /private/var/s9dev -cf - bin/s9hid bin/s9frames' | tar -C "$W" -xf - 2>/dev/null
mkdir -p "$W/ngpu"
$SSH 'tar -C /private/var/ngpu -cf - .' | tar -C "$W/ngpu" -xf - 2>/dev/null
bad=0
for f in bin/s9hid bin/s9frames; do cmp -s "$D/$f" "$W/$f" && echo "same: s9dev/$f" || { echo "DIFFERS: s9dev/$f"; bad=1; }; done
for f in $GFILES; do cmp -s "$G/$f" "$W/ngpu/$f" && echo "same: ngpu/$f" || { echo "DIFFERS: ngpu/$f"; bad=1; }; done
extra=$(cd "$W/ngpu" && find . -type f | sed 's|^\./||' | sort | comm -23 - <(echo "$GFILES"))
[ -z "$extra" ] || echo "on the phone only (left as is): $extra"
rm -rf "$W"
[ $bad = 0 ] && echo "all copies match the Mac's" || { echo "a copy differs"; exit 1; }
