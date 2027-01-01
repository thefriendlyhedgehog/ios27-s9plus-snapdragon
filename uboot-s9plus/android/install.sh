#!/bin/bash
# Install an Android boot image as an OS for U-Boot's menu:
# /cache/uboot/os/<name>/boot.img on the phone.
#
#   install.sh <boot.img> [name] [saved.dtb]
#
# name defaults to lineage, U-Boot's default OS (default_os, which
# /cache/uboot/uboot.env can change). saved.dtb is an optional fallback
# device tree, a copy of /sys/firmware/fdt from a boot of that kernel by
# Samsung's ABL; U-Boot normally builds the device tree itself. Works over adb
# in OrangeFox, or in Android with root (root adb, or Magisk's su).
# ANDROID_SERIAL or unixnu-s9plus/serial.local picks the phone. Each file is
# copied beside the one it replaces, checked and then renamed over it, so /cache
# needs room for both, and a failure leaves the installed OS as it was.
set -euo pipefail

BOOT="${1:?usage: install.sh <boot.img> [name] [saved.dtb]}"
NAME="${2:-lineage}"
DTB="${3:-}"
DIR="/cache/uboot/os/$NAME"

head -c 8 "$BOOT" | grep -q 'ANDROID!' || { echo "$BOOT is not an Android boot image" >&2; exit 1; }
case "$NAME" in */*|*=*|.*|*' '*) echo "bad OS name: $NAME" >&2; exit 1;; esac

. "$(dirname "$0")/../../unixnu-s9plus/serial.sh"

if [ "$(adb get-state)" = recovery ]; then
	TMP=/tmp
	phone() { adb shell "$1"; }
elif [ "$(adb shell id -u | tr -d '\r')" = 0 ]; then
	# Root adb (Lineage's Rooted debugging), which has no su
	TMP=/data/local/tmp
	phone() { adb shell "$1"; }
else
	TMP=/data/local/tmp
	phone() { adb shell "su -c '$1'"; }
fi

# put <file> <name in $DIR>
put() {
	local want got
	want=$(shasum -a 256 "$1" | cut -d' ' -f1)
	adb push "$1" "$TMP/uboot-$2" > /dev/null
	got=$(phone "mkdir -p $DIR && cp $TMP/uboot-$2 $DIR/$2.new && sha256sum $DIR/$2.new" | cut -d' ' -f1) || got=
	phone "rm -f $TMP/uboot-$2"
	if [ "$got" != "$want" ]; then
		phone "rm -f $DIR/$2.new"
		echo "couldn't copy $1 to $DIR (is /cache full?): $DIR/$2 is as it was" >&2
		exit 1
	fi
	phone "mv $DIR/$2.new $DIR/$2 && chmod 644 $DIR/$2 && sync"
}

put "$BOOT" boot.img
[ -z "$DTB" ] || put "$DTB" saved.dtb
phone "sha256sum $DIR/*"
shasum -a 256 "$BOOT" ${DTB:+"$DTB"}
