#!/bin/bash
# Make the root partition (#30 unixnu) hold a new image, writing only the 4 KiB blocks that differ from the image it holds now:
#   unixnu-s9plus/root-put.sh NOW.img NEW.img
# e.g. root-put.sh out/root-copy/orig-24B156.img out/root-copy/data-24B156.img    (the Data volume in #30's container,
#      docs/ios26-27.md "Plan: a Data volume in #30's container"), and the other way round to roll back.
# As data-put.sh does for #32, with three differences: the phone's #30 must hash to NOW.img before anything is written (so it
# writes onto exactly what it was computed against); the changed blocks are staged in a tmpfs directory under /dev, not in
# /data, so the only flash written is #30; and it refuses while a UniXNU test is staged (/cache/uboot holds more than
# android.env and os). The phone must be in Lineage with adb root available. #30's hash must then match NEW.img.
set -euo pipefail
cd "$(dirname "$0")"
NOW=$1 NEW=$2
. ./serial.sh
ADB="adb -s $ANDROID_SERIAL"
[ -f "$NOW" ] && [ -f "$NEW" ] || { echo "usage: root-put.sh NOW.img NEW.img"; exit 1; }
[ "$(stat -f %z "$NOW")" = "$(stat -f %z "$NEW")" ] || { echo "the images differ in size"; exit 1; }
$ADB root >/dev/null 2>&1 || true
$ADB wait-for-device
for i in $(seq 1 15); do [ "$($ADB shell id -u 2>/dev/null | tr -d '\r')" = 0 ] && break; sleep 2; done
[ "$($ADB shell id -u | tr -d '\r')" = 0 ] || { echo "no adb root"; exit 1; }
[ "$($ADB shell readlink /dev/block/by-name/unixnu | tr -d '\r')" = /dev/block/sda30 ] || { echo "unixnu is not sda30"; exit 1; }
[ "$($ADB shell 'blockdev --getsize64 /dev/block/sda30' | tr -d '\r')" = "$(stat -f %z "$NOW")" ] || { echo "#30 is not the images' size"; exit 1; }
STAGED=$($ADB shell 'ls /cache/uboot' | tr -d '\r' | sort | tr '\n' ' ')
[ "$STAGED" = "android.env os " ] || { echo "/cache/uboot holds: $STAGED; a test is staged"; exit 1; }
echo "hashing #30 on the phone and both images..."
PHONE=$($ADB shell 'sha256sum /dev/block/sda30' | awk '{print $1}')
HAVE=$(shasum -a 256 "$NOW" | awk '{print $1}')
WANT=$(shasum -a 256 "$NEW" | awk '{print $1}')
if [ "$PHONE" = "$WANT" ]; then echo "#30 already holds NEW.img (${WANT:0:12}...)"; $ADB unroot >/dev/null 2>&1 || true; exit 0; fi
[ "$PHONE" = "$HAVE" ] || { echo "#30 (${PHONE:0:12}...) is not NOW.img (${HAVE:0:12}...): nothing written"; exit 1; }
W=$(mktemp -d)
python3 -I - "$NOW" "$NEW" "$W/blocks.bin" "$W/apply.sh" <<'EOF'
import sys
B = 4096
a, b = open(sys.argv[1], 'rb'), open(sys.argv[2], 'rb')
changed, at = [], 0
while True:
    x, y = a.read(B * 256), b.read(B * 256)
    if not x:
        break
    if x != y:
        changed += [at + k // B for k in range(0, len(x), B) if x[k:k + B] != y[k:k + B]]
    at += len(x) // B
runs = []
for n in changed:
    if runs and runs[-1][0] + runs[-1][1] == n:
        runs[-1][1] += 1
    else:
        runs.append([n, 1])
out, lines, off = open(sys.argv[3], 'wb'), ['set -e'], 0
for start, count in runs:
    b.seek(start * B)
    out.write(b.read(count * B))
    lines.append(f'dd if=/dev/s9put/blocks.bin of=/dev/block/sda30 bs={B} skip={off} seek={start} count={count} conv=notrunc 2>/dev/null')
    off += count
lines.append('sync')
open(sys.argv[4], 'w').write('\n'.join(lines) + '\n')
print(f'{len(changed)} blocks ({len(changed) * B >> 20} MiB) in {len(runs)} runs, blocks {changed[0] if changed else None}-{changed[-1] if changed else None}')
EOF
# The tmpfs holds the blocks plus 16 MiB (the apply script); a fixed 256m was too small for root28's 260 MiB rollback.
MIB=$(( ($(stat -f %z "$W/blocks.bin") >> 20) + 16 ))
[ "$MIB" -le 1024 ] || { echo "$MIB MiB of changed blocks is more than this stages at once"; rm -rf "$W"; exit 1; }
$ADB shell "mkdir -p /dev/s9put && mount -t tmpfs -o size=${MIB}m tmpfs /dev/s9put"
$ADB push "$W/blocks.bin" /dev/s9put/blocks.bin >/dev/null || { echo "push failed: nothing written"; $ADB shell 'umount /dev/s9put; rmdir /dev/s9put'; exit 1; }
$ADB push "$W/apply.sh" /dev/s9put/apply.sh >/dev/null
[ "$($ADB shell 'sha256sum /dev/s9put/blocks.bin' | awk '{print $1}')" = "$(shasum -a 256 "$W/blocks.bin" | awk '{print $1}')" ] ||
	{ echo "the staged blocks differ: nothing written"; $ADB shell 'umount /dev/s9put; rmdir /dev/s9put'; exit 1; }
echo "writing #30..."
$ADB shell 'sh /dev/s9put/apply.sh; echo 3 > /proc/sys/vm/drop_caches'
$ADB shell 'umount /dev/s9put; rmdir /dev/s9put'
GOT=$($ADB shell 'sha256sum /dev/block/sda30' | awk '{print $1}')
$ADB unroot >/dev/null 2>&1 || true
rm -rf "$W"
[ "$GOT" = "$WANT" ] || { echo "#30 (${GOT:0:12}...) does not match NEW.img (${WANT:0:12}...): it is partly written, and this script
won't touch it again. Before starting iOS, write a whole image: install/p30-put.sh write NEW.img (or NOW.img to go back)"; exit 1; }
echo "#30 now holds NEW.img (sha256 ${WANT:0:12}...)"
