#!/bin/bash
# The microSD card UEFI boots from, handled from Lineage over root adb.
#
#   card.sh format   WIPE the card: GPT with a 1 GiB FAT32 EFI system
#                    partition (S9ESP), the rest left free for OSes; then
#                    'update'
#   card.sh update   copy rEFInd (EFI/BOOT/BOOTAA64.EFI, with
#                    card/refind.conf), the UEFI Shell (EFI/tools/
#                    shellaa64.efi), S9Diag and SvamTest (EFI/S9/) to the ESP,
#                    and mainline Linux (EFI/linux: Image, DT, initramfs) if
#                    out/linux has it
#   card.sh default [entry]  make rEFInd boot <entry> (part of its title,
#                    e.g. "Windows 11") after its timeout; with no
#                    entry, back to card/refind.conf (iOS marked, nothing
#                    starts by itself). With an entry it starts after 3 s,
#                    the plain conf stays as EFI/BOOT/refind.base.conf,
#                    which "Windows 11" puts back when it starts, and any
#                    S9Diag report is saved (out/s9diag-<time>.txt) and
#                    cleared, so S9Diag resets if the phone comes back
#   card.sh root [wipe]  add partition 2, S9ROOT: 16 GiB of ext4 after the
#                    ESP and S9Diag's report area, for Linux's root file
#                    system (linux-s9plus/alpine). With 'wipe', reformat an
#                    existing S9ROOT
#   card.sh put <dir>  copy <dir>'s contents into the ESP's root, over what's
#                    there (Windows' boot files: windows-s9plus/winpe.sh)
#   card.sh logs [file]  read S9Diag's report from the card's raw free space
#                    after the ESP (default out/s9diag.txt), then clear it so
#                    the next boot reports again; and copy rEFInd's log
#                    (EFI/BOOT/refind.log) to out/refind.log
#
# Uses Lineage's own sgdisk and newfs_msdos. Works through vold's mount of
# the ESP (/mnt/media_rw/<uuid>) if there is one, so it's never mounted twice;
# vold doesn't always notice the new partition, and then it's mounted briefly
# at /data/local/tmp/esp instead.
#
# ANDROID_SERIAL or unixnu-s9plus/serial.local picks the phone (serial.sh).
set -euo pipefail
S=$(cd "$(dirname "$0")" && pwd)
. "$S/../unixnu-s9plus/serial.sh"
DISK=/dev/block/mmcblk0
SHELL_EFI=$S/out/Shell.efi
DIAG_EFI=$S/out/S9Diag.efi
SVAM_EFI=$S/out/SvamTest.efi
PROBE_EFI=$S/out/HypProbe.efi
LINK_EFI=$S/out/UsbLink.efi
# rEFInd's binary release, fetched once into out/ and checked against the
# SHA-1 on its SourceForge page
REFIND_VER=0.14.2
REFIND_SHA1=8970902aa4a8f376bd3d10cff172521f13640649
REFIND_ZIP=$S/out/refind-bin-$REFIND_VER.zip
REFIND_EFI=$S/out/refind/refind_aa64.efi
# Mainline Linux for rEFInd's "Mainline Linux" entry, from linux-s9plus's
# build: arch/arm64/boot/Image, the pstore DT and initramfs.cpio.gz
LINUX=$S/out/linux
# S9Diag's report: 128 sectors right after the ESP (see S9Diag.c)
REPORT_LBA=2099200
REPORT_BLOCKS=128
# Partition 2 (S9ROOT): from the first 1 MiB boundary after the report, 16
# GiB, type 8305 (Linux root, ARM64), which vold leaves alone
ROOT_START=2101248
ROOT_SIZE=16G
TMPMNT=/data/local/tmp/esp

sh_() { adb shell "$1"; }
refind() {	# out/refind/refind_aa64.efi from the release zip
	[ -f "$REFIND_EFI" ] && return 0
	mkdir -p "$S/out"
	[ -f "$REFIND_ZIP" ] || curl -fsSL -o "$REFIND_ZIP" \
		"https://sourceforge.net/projects/refind/files/$REFIND_VER/refind-bin-$REFIND_VER.zip/download"
	if [ "$(shasum -a 1 "$REFIND_ZIP" | cut -d' ' -f1)" != "$REFIND_SHA1" ]; then
		echo "$REFIND_ZIP doesn't match rEFInd's published SHA-1" >&2; rm -f "$REFIND_ZIP"; exit 1
	fi
	mkdir -p "$S/out/refind"
	unzip -jo -q "$REFIND_ZIP" "refind-bin-$REFIND_VER/refind/refind_aa64.efi" -d "$S/out/refind"
}
have_files() {	# what 'update' copies, checked before 'format' wipes anything
	local f
	for f in "$SHELL_EFI" "$DIAG_EFI"; do
		[ -f "$f" ] || { echo "$f is missing: build.sh makes it beside the UEFI image; copy its whole out/ here" >&2; exit 1; }
	done
	refind
}
esp_dir() {	# where the ESP is mounted: vold's mount, or a brief one of ours
	local d t
	# Just after Lineage boots, vold may be probing the card, and our mount
	# fails busy (2026-10-31): try for 30 s
	for ((t = 0; t < 15; t++)); do
		d=$(sh_ "for d in /mnt/media_rw/*; do [ -f \$d/s9esp.tag ] && echo \$d; done" | tr -d '\r')
		[ -n "$d" ] && { echo "$d"; return 0; }
		sh_ "mountpoint -q $TMPMNT || { mkdir -p $TMPMNT && mount -t vfat ${DISK}p1 $TMPMNT; } && [ -f $TMPMNT/s9esp.tag ]" >/dev/null 2>&1 &&
			{ echo "$TMPMNT"; return 0; }
		sleep 2
	done
	return 1
}
esp_done() { sh_ "sync; if mountpoint -q $TMPMNT; then umount $TMPMNT; fi; rmdir $TMPMNT 2>/dev/null" || true; }
report_take() {	# S9Diag's report into $1, then cleared on the card; fails if there's none
	adb exec-out "dd if=$DISK bs=512 skip=$REPORT_LBA count=$REPORT_BLOCKS 2>/dev/null" | tr -d '\000' > "$1"
	if head -1 "$1" | grep -q '^S9DIAG'; then
		sh_ "dd if=/dev/zero of=$DISK bs=512 seek=$REPORT_LBA count=$REPORT_BLOCKS 2>/dev/null; sync"
		return 0
	fi
	rm -f "$1"; return 1
}

adb root >/dev/null 2>&1; sleep 2; adb wait-for-device
sh_ id | grep -q uid=0 || { echo "no root adb (Lineage: Developer options, Rooted debugging)"; exit 1; }
# Only ever the microSD card: refuse anything that isn't an SD card
[ "$(sh_ "cat /sys/block/mmcblk0/device/type" | tr -d '\r')" = SD ] || { echo "$DISK is not an SD card"; exit 1; }

case "${1:-}" in
format)
	have_files
	echo "Wiping the microSD card ($(sh_ "cat /sys/block/mmcblk0/device/name" | tr -d '\r'))"
	for v in $(sh_ "sm list-volumes public" | awk '$2 == "mounted" {print $1}' | grep '^public:179,'); do
		sh_ "sm unmount $v"
	done
	sh_ "sgdisk --zap-all $DISK >/dev/null; sgdisk --new=1:2048:+1G --typecode=1:EF00 --change-name=1:S9ESP $DISK && blockdev --rereadpt $DISK"
	for ((t = 0; t < 20; t++)); do sh_ "[ -b ${DISK}p1 ]" && break; sleep 1; done
	# vold may have mounted the new partition already; format it unmounted
	for v in $(sh_ "sm list-volumes public" | awk '$2 == "mounted" {print $1}' | grep '^public:179,'); do
		sh_ "sm unmount $v"
	done
	sh_ "newfs_msdos -F 32 -c 8 -L S9ESP ${DISK}p1 >/dev/null"
	# Tag it so the Shell script (and esp_dir) can tell the card's ESP from
	# the FAT partitions on UFS
	sh_ "mkdir -p $TMPMNT && mount -t vfat ${DISK}p1 $TMPMNT && echo S9ESP > $TMPMNT/s9esp.tag"
	esp_done
	sh_ "sgdisk --print $DISK"
	exec "$0" update
	;;
update)
	have_files
	D=$(esp_dir) || { echo "the ESP isn't mounted (format the card first?)"; exit 1; }
	T=/data/local/tmp/s9card
	sh_ "rm -rf $T && mkdir -p $T"
	adb push "$REFIND_EFI" $T/BOOTAA64.EFI >/dev/null
	adb push "$S/card/refind.conf" $T/refind.conf >/dev/null
	adb push "$SHELL_EFI" $T/shellaa64.efi >/dev/null
	adb push "$S/card/S9Once/startup.nsh" $T/startup.nsh >/dev/null
	adb push "$DIAG_EFI" $T/S9Diag.efi >/dev/null
	[ -f "$SVAM_EFI" ] && adb push "$SVAM_EFI" $T/SvamTest.efi >/dev/null
	[ -f "$PROBE_EFI" ] && adb push "$PROBE_EFI" $T/HypProbe.efi >/dev/null
	[ -f "$LINK_EFI" ] && adb push "$LINK_EFI" $T/UsbLink.efi >/dev/null
	# The Shell's startup.nsh (it used to run S9Diag) is gone: S9Diag is a
	# rEFInd entry of its own now
	if [ -f "$LINUX/Image" ]; then
		adb push "$LINUX/Image" "$LINUX/star2qlte-pstore.dtb" "$LINUX/initramfs.cpio.gz" $T/ >/dev/null
		sh_ "mkdir -p $D/EFI/linux && cp $T/Image $T/star2qlte-pstore.dtb $T/initramfs.cpio.gz $D/EFI/linux/"
	fi
	sh_ "mkdir -p $D/EFI/BOOT $D/EFI/tools $D/EFI/S9 $D/EFI/S9Once && cp $T/BOOTAA64.EFI $T/refind.conf $D/EFI/BOOT/ && cp $T/shellaa64.efi $D/EFI/tools/ && cp $T/shellaa64.efi $T/startup.nsh $D/EFI/S9Once/ && cp $T/S9Diag.efi $D/EFI/S9/ && { [ ! -f $T/SvamTest.efi ] || cp $T/SvamTest.efi $D/EFI/S9/; } && { [ ! -f $T/HypProbe.efi ] || cp $T/HypProbe.efi $D/EFI/S9/; } && { [ ! -f $T/UsbLink.efi ] || cp $T/UsbLink.efi $D/EFI/S9/; } && rm -f $D/startup.nsh $D/EFI/BOOT/startup.nsh && rm -rf $T $D/logs && sync"
	sh_ "ls -lR $D/EFI $D/s9esp.tag"
	esp_done
	;;
default)
	D=$(esp_dir) || { echo "the ESP isn't mounted (format the card first?)"; exit 1; }
	adb push "$S/card/refind.conf" /data/local/tmp/refind.conf >/dev/null
	if [ -n "${2:-}" ]; then
		# The plain conf stays beside it as refind.base.conf, which "Windows
		# 11" (card/S9Once/startup.nsh) puts back before Windows starts
		sh_ "cp /data/local/tmp/refind.conf $D/EFI/BOOT/refind.base.conf"
		sh_ "sed -i 's|^default_selection .*|default_selection \"$2\"|; s|^timeout .*|timeout 3|' /data/local/tmp/refind.conf"
		# That S9Diag is the reset that brings back Lineage, but with a
		# report already on the card it only prints it and returns to
		# rEFInd's menu, which then has no timeout (2026-10-31): keep the
		# report and clear it
		R=$S/out/s9diag-$(date +%Y%m%d-%H%M%S).txt
		if report_take "$R"; then echo "(S9Diag's last report saved to $R and cleared on the card)"; fi
	else
		sh_ "rm -f $D/EFI/BOOT/refind.base.conf"
	fi
	sh_ "mv /data/local/tmp/refind.conf $D/EFI/BOOT/refind.conf && sync && grep ^default_selection $D/EFI/BOOT/refind.conf"
	esp_done
	;;
root)
	if [ "$(sh_ "sgdisk --info=2 $DISK" | tr -d '\r' | grep -c S9ROOT)" = 1 ]; then
		[ "${2:-}" = wipe ] || { echo "S9ROOT already exists ('card.sh root wipe' reformats it)"; exit 1; }
	else
		# The kernel only rereads the table with nothing on the card mounted
		for v in $(sh_ "sm list-volumes public" | awk '$2 == "mounted" {print $1}' | grep '^public:179,'); do
			sh_ "sm unmount $v"
		done
		sh_ "sgdisk --new=2:$ROOT_START:+$ROOT_SIZE --typecode=2:8305 --change-name=2:S9ROOT $DISK && blockdev --rereadpt $DISK"
		for ((t = 0; t < 20; t++)); do sh_ "[ -b ${DISK}p2 ]" && break; sleep 1; done
	fi
	sh_ "grep -q ^PARTNAME=S9ROOT /sys/class/block/mmcblk0p2/uevent" || { echo "${DISK}p2 isn't S9ROOT"; exit 1; }
	sh_ "mke2fs -q -F -t ext4 -L S9ROOT ${DISK}p2"
	sh_ "sgdisk --print $DISK"
	;;
put)
	[ -d "${2:-}" ] || { echo "card.sh put <dir>"; exit 1; }
	D=$(esp_dir) || { echo "the ESP isn't mounted (format the card first?)"; exit 1; }
	T=/data/local/tmp/s9put
	sh_ "rm -rf $T"
	adb push "$2" $T >/dev/null
	# A new UniXNU menu replaces S9Log's saved one too: a one-shot reboot keeps the menu's own file as unixnu.toml.s9keep
	# until a boot with no request puts it back, and a run that ended in Lineage left it there; the next run's chained
	# reboots then edited that stale copy, and a plain boot put it back over the new menu (m4-ios27-g4b, g4e)
	KEEP=
	[ -f "$2/EFI/UniXNU/unixnu.toml" ] && KEEP="rm -f $D/EFI/UniXNU/unixnu.toml.s9keep && "
	sh_ "cp -R $T/. $D/ && ${KEEP}rm -rf $T && sync && df -h $D | tail -1"
	esp_done
	;;
logs)
	OUT=${2:-$S/out/s9diag.txt}
	mkdir -p "$(dirname "$OUT")"
	if report_take "$OUT"; then
		cat "$OUT"
		echo "(saved to $OUT; cleared on the card)"
	else
		echo "no S9Diag report on the card"
	fi
	# rEFInd's log of the last boot through it; S9Diag's old FAT test files
	if D=$(esp_dir); then
		# (UTF-16 with CRLFs)
		adb exec-out "cat $D/EFI/BOOT/refind.log 2>/dev/null" | iconv -f UTF-16 -t UTF-8 | tr -d '\r' > "$S/out/refind.log" || true
		[ -s "$S/out/refind.log" ] && echo "(rEFInd's log: $S/out/refind.log)"
		sh_ "rm -f $D/s9t-*; sync"
		esp_done
	fi
	;;
*)
	sed -n '2,17p' "$0"; exit 1
	;;
esac
