#!/bin/bash
# Read or write the whole of #30 (unixnu) or #31 (unixnu-sysos) from Lineage with root adb, checked by hash both ways:
#
#   install/p30-put.sh backup OUT.img     #30 -> OUT.img on the Mac (refuses to overwrite)
#   install/p30-put.sh write IMG          IMG -> #30, 64 MiB at a time through a tmpfs under /dev (nothing goes to /data)
#   PART=31 install/p30-put.sh write IMG  the same for #31, with make-unixnu-root-image.py's unixnu-systemos.img
#
# A write whose bytes are already on the phone writes nothing.
#
# The phone must be idle in Lineage with /cache/uboot holding only android.env and os, and #30 unmounted. A write first checks
# that IMG is exactly #30's size and, if IMG.sha256 is beside it, that IMG still hashes to it; then it hashes #30 when it's done and
# compares with IMG. The way relayout.sh wrote #30 on 2026-11-28 (docs/ios26-27.md). ANDROID_SERIAL or unixnu-s9plus/serial.local
# picks the phone (serial.sh).
set -euo pipefail
. "$(dirname "$0")/../serial.sh"
SERIAL=$ANDROID_SERIAL
a() { adb -s "$SERIAL" "$@"; }
sh_() { a shell "$@" | tr -d '\r'; }
log() { echo "$(date +%T) $*"; }
MODE=${1:?backup|write}; FILE=${2:?image}
case "${PART:-30}" in
30) NAME=unixnu ;;
31) NAME=unixnu-sysos ;;
*) echo "PART is 30 or 31"; exit 1 ;;
esac
N_=${PART:-30} DEV=/dev/block/sda${PART:-30}
a root >/dev/null 2>&1 || true; a wait-for-device
for i in $(seq 1 15); do [ "$(sh_ id -u)" = 0 ] && break; sleep 2; done
[ "$(sh_ id -u)" = 0 ] || { echo "no adb root"; exit 1; }
[ "$(sh_ getprop sys.boot_completed)" = 1 ] || { echo "Lineage isn't up"; exit 1; }
[ "$(sh_ 'ls /cache/uboot' | sort | tr '\n' ' ')" = "android.env os " ] || { echo "/cache/uboot isn't idle: a test is staged"; exit 1; }
[ "$(sh_ "readlink /dev/block/by-name/$NAME")" = "$DEV" ] || { echo "$NAME isn't $DEV"; exit 1; }
sh_ "grep '$DEV ' /proc/mounts" | grep -q . && { echo "#$N_ is mounted"; exit 1; }
SIZE=$(sh_ "blockdev --getsize64 $DEV")
case "$MODE" in
backup)
	[ -e "$FILE" ] && { echo "refuse to overwrite $FILE"; exit 1; }
	log "reading #$N_ ($((SIZE >> 20)) MiB) into $FILE"
	a exec-out "dd if=$DEV bs=4194304 2>/dev/null" > "$FILE.partial"
	[ "$(stat -f %z "$FILE.partial")" = "$SIZE" ] || { echo "short read: $(stat -f %z "$FILE.partial") of $SIZE bytes"; exit 1; }
	log "hashing on both sides"
	phone=$(sh_ "sha256sum $DEV" | cut -d' ' -f1) mac=$(shasum -a 256 "$FILE.partial" | cut -d' ' -f1)
	[ "$phone" = "$mac" ] || { echo "the copy (${mac:0:12}) isn't #$N_ (${phone:0:12})"; exit 1; }
	mv "$FILE.partial" "$FILE"; echo "$mac  $(basename "$FILE")" > "$FILE.sha256"; chmod 444 "$FILE"
	log "backup ok: sha256 $mac"
	;;
write)
	[ "$(stat -f %z "$FILE")" = "$SIZE" ] || { echo "$FILE isn't #$N_'s size ($SIZE bytes)"; exit 1; }
	want=$(shasum -a 256 "$FILE" | cut -d' ' -f1)
	# A hash file beside the image says what it should be: a damaged or since-changed image stops here, before anything is written
	kept=$(cut -d' ' -f1 "$FILE.sha256" 2>/dev/null || true)
	[ -z "$kept" ] || [ "$kept" = "$want" ] || { echo "$FILE hashes ${want:0:12}, $FILE.sha256 says ${kept:0:12}: nothing written"; exit 1; }
	log "comparing with what #$N_ holds"
	if [ "$(sh_ "sha256sum $DEV" | cut -d' ' -f1)" = "$want" ]; then log "#$N_ already is $FILE (${want:0:12}): nothing to write"; a unroot >/dev/null 2>&1 || true; exit 0; fi
	CH=16384; N=$((SIZE / 4096)); total=$(( (N + CH - 1) / CH ))
	W=$(mktemp -d); trap 'rm -rf "$W"; sh_ "umount /dev/s9put 2>/dev/null; rmdir /dev/s9put 2>/dev/null" || true' EXIT
	sh_ 'mkdir -p /dev/s9put && mount -t tmpfs -o size=80m tmpfs /dev/s9put'
	log "writing $FILE (${want:0:12}) to #$N_ in $total chunks"
	for i in $(seq 0 $((total - 1))); do
		n=$(( N - i * CH < CH ? N - i * CH : CH ))
		dd if="$FILE" of="$W/chunk" bs=4096 skip=$((i * CH)) count=$n 2>/dev/null
		a push "$W/chunk" /dev/s9put/chunk >/dev/null
		sh_ "dd if=/dev/s9put/chunk of=$DEV bs=4096 seek=$((i * CH)) count=$n conv=notrunc 2>/dev/null && rm /dev/s9put/chunk"
		[ $((i % 32)) = 0 ] && log "chunk $i of $total"
	done
	sh_ 'sync; echo 3 > /proc/sys/vm/drop_caches'
	got=$(sh_ "sha256sum $DEV" | cut -d' ' -f1)
	[ "$got" = "$want" ] || { log "FAILED: #$N_ hashes ${got:0:12}, not ${want:0:12}: run the write again before starting iOS"; exit 1; }
	log "write ok: #$N_ = $FILE (${want:0:12})"
	sh_ 'umount /dev/s9put && rmdir /dev/s9put'; trap 'rm -rf "$W"' EXIT    # while root: the EXIT trap runs after unroot
	;;
*) echo "usage: p30-put.sh backup OUT.img | write IMG"; exit 1 ;;
esac
a unroot >/dev/null 2>&1 || true
