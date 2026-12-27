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
set -euo pipefail

BOOT="${1:?usage: install.sh <boot.img> [name] [saved.dtb]}"
NAME="${2:-lineage}"
DTB="${3:-}"
DIR="/cache/uboot/os/$NAME"

head -c 8 "$BOOT" | grep -q 'ANDROID!' || { echo "$BOOT is not an Android boot image" >&2; exit 1; }
case "$NAME" in */*|*=*|.*|*' '*) echo "bad OS name: $NAME" >&2; exit 1;; esac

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

adb push "$BOOT" $TMP/uboot-boot.img > /dev/null
cmd="mkdir -p $DIR && mv $TMP/uboot-boot.img $DIR/boot.img"
if [ -n "$DTB" ]; then
	adb push "$DTB" $TMP/uboot-saved.dtb > /dev/null
	cmd="$cmd && mv $TMP/uboot-saved.dtb $DIR/saved.dtb"
fi
phone "$cmd && chmod 644 $DIR/* && sync && sha256sum $DIR/*"
shasum -a 256 "$BOOT" ${DTB:+"$DTB"}
