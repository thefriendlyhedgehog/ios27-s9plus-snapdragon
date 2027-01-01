#!/bin/bash
# Boot the UEFI image once from U-Boot, with no buttons and no fastboot (after
# a warm reboot from Lineage, U-Boot's fastboot doesn't reach the Mac).
#
#   uefi-s9plus/once.sh [image]
#   OFF=1 REFIND="Windows 11" uefi-s9plus/once.sh [image]
#   BOOT='run boot_sd' uefi-s9plus/once.sh
#
# BOOT= runs these U-Boot commands once instead of booting the image, e.g. a
# menu entry's own ('setenv os uefi-debug; run boot_os', 'run boot_sd').
# OFF=1 powers the phone off instead of rebooting it. With the cable in, it
# comes straight back on for the charging screen, through ABL and U-Boot,
# and the override boots UEFI instead: a power cycle with no Lineage kernel
# in between (which leaves the USB-C chip set up), and no buttons.
# REFIND= makes rEFInd boot that entry after its timeout for the run
# (card.sh default), so nothing needs a key either.
#
# Start with the phone in Lineage with adb. The image and the mainline DT go
# to /cache/uboot/test/, and /cache/uboot/uboot.env replaces U-Boot's bootcmd
# for the run, the same way linux-s9plus/debug/freeze-test.sh does: U-Boot
# sets a marker in DRAM and boots UEFI; on the next start it finds the
# marker, clears it and boots Lineage. UEFI has no watchdog running, so
# whether it hangs or reaches its menu, it stays there: hold Power and
# Volume Down until the phone restarts. The script then removes the override.
# If the phone boots UEFI again instead of Lineage (UEFI may have used the
# marker's memory), hold Volume Down at the restart and pick lineage.
# The marker's value is new for each run: DRAM keeps it across warm resets,
# and a marker left set by an earlier run once sent the phone straight back
# to Lineage. If loading or booting the image fails, U-Boot pauses on its
# error (any key goes on to Lineage).
set -u
S=$(cd "$(dirname "$0")" && pwd)
IMG=${1:-$S/out/Mu-star2qlte.img}
# DTB= picks another DT (for a Linux image, which uses it)
DTB=${DTB:-$S/star2qltePkg/FdtBlob/sdm845-samsung-star2qlte.dtb}
ENV=/cache/uboot/uboot.env
DIR=/cache/uboot/test
# Same marker addresses as freeze-test.sh: eight words at ...bf0 (bit 10
# clear, so a reset doesn't lose them) in ramoops' dmesg zone
MARKS="0xa1307bf0 0xa130fbf0 0xa1317bf0 0xa131fbf0 0xa1327bf0 0xa132fbf0 0xa1337bf0 0xa133fbf0"
MAGIC=$(printf '0x%08x' $(( (RANDOM << 16 | RANDOM) | 0x10000000 )))
seen1= seen2= clear= set= n=0
for a in $MARKS; do
	t="if itest.l *$a == $MAGIC; then setenv ftest_seen 1; fi; "
	if [ $((n++)) -lt 4 ]; then seen1+=$t; else seen2+=$t; fi
	clear+="mw.l $a 0; "
	set+="mw.l $a $MAGIC; "
done
# UEFI ignores the DT, but bootm wants one for a v1 image
IMAGE_BOOT='ext4load ${android_dev} ${loadaddr} /uboot/test/uefi.img && ext4load ${android_dev} ${fdt_addr_r} /uboot/test/uefi.dtb && bootm ${loadaddr} ${loadaddr} ${fdt_addr_r}'
UENV=("ftest_check1=$seen1"
	"ftest_check2=$seen2"
	"ftest_clear=$clear"
	"ftest_set=$set"
	"ftest_boot=${BOOT:-$IMAGE_BOOT}"
	'ftest_pmsg=mw.l 0xa13c0100 0; setenv ftest_fix 0; if itest.l *0xa13c0000 != 0x43474244; then setenv ftest_fix 1; fi; if itest.l *0xa13c0004 != 0; then setenv ftest_fix 1; fi; if itest.l *0xa13c0008 == 0; then setenv ftest_fix 1; fi; if itest.l *0xa13c0008 > 0x3fbf4; then setenv ftest_fix 1; fi; if itest.l *0xa13c0008 < 0; then setenv ftest_fix 1; fi; if test ${ftest_fix} = 1; then mw.l 0xa13c0000 0x43474244; mw.l 0xa13c0004 0; mw.l 0xa13c0008 0x3fbf4; mw.l 0xa13c0100 0x58463953; fi; true'
	'bootcmd=setenv ftest_seen 0; run ftest_check1; run ftest_check2; run ftest_checkufs; run ftest_checkesp; run ftest_checkbox; run ftest_checkmisc; if test ${ftest_seen} = 1; then run ftest_clear; run ftest_pmsg; else run ftest_set; run ftest_boot; pause; fi; setenv os ${default_os}; run boot_os; pause; run menucmd')
# ftest_pmsg (2026-12-03): the reset that ends a run often damages the 4.9 pmsg header at 0xa13c0000 (signature "DBGC",
# start 0, size), and Lineage's ramoops then drops the whole zone: no pmsg-ramoops-0, so no firmware log, XNU console or
# s9box (m4-ios27-raw1, box2, box3, daily1 and others: 62-byte .pmsg files). On the way back to Lineage, U-Boot rewrites a
# header that is wrong (bad signature, start not 0, size 0 or over the 0x3fbf4 that XNU's pmsg console sets) and leaves
# "S9FX" at 0xa13c0100 (in the header's padding, which no reader uses) so timed-run.sh can say so. Whatever the reset
# kept of the data is then readable; what it didn't keep reads as garbage, which xnu-log.py and box-decode.py cope with.

# DRAM can't be trusted to keep the markers (m4-ios27-a-fast, -b-dbg: 3 of 4 resets lost it, and iOS booted again and
# again). So a run also leaves its magic on the card as EFI/UniXNU/run.token (4 bytes, little-endian; REFIND= runs only), and
# unixnu-s9plus's S9Log.efi copies it to run.seen when it starts. Here that file counts as a marker: once UEFI got as far as
# S9Log, the next start is Lineage's whatever DRAM kept. The card's mmc number isn't fixed, so both are tried. A stale run.seen
# holds an older run's magic and doesn't match.
# Except when XNU asked for another boot (dev-ssh.sh --reboot ios|menu|ENTRY): it leaves a mailbox ("S9RB" at +0x7B00 of the
# same eight 32 KiB, Sdm845UfsProbe.cpp rebootPrepare), and while any copy has the magic, UEFI comes again. S9Log clears the
# mailbox on that boot. If that DRAM is lost too, the run ends in Lineage, which is the safe side.
BOXES="0xa1307b00 0xa130fb00 0xa1317b00 0xa131fb00 0xa1327b00 0xa132fb00 0xa1337b00 0xa133fb00"
box=
for a in $BOXES; do box+="if itest.l *$a == 0x42523953; then setenv ftest_seen 0; fi; "; done
UENV+=("ftest_checkesp=for ftest_d in 0 1; do if fatload mmc \${ftest_d}:1 \${loadaddr} /EFI/UniXNU/run.seen 4; then if itest.l *\${loadaddr} == $MAGIC; then setenv ftest_seen 1; fi; fi; done"
	"ftest_checkbox=$box"
	'ftest_checkmisc=if part start scsi 0 misc ftest_mp; then setexpr ftest_mb ${ftest_mp} + 0xff; if scsi read ${loadaddr} ${ftest_mb} 1; then if itest.l *${loadaddr} == 0x42523953; then setenv ftest_seen 0; fi; fi; fi')
# The mailbox also goes to UFS (2026-11-28): the last 4 KiB block of LUN 0's "misc" (1 MiB, 256 blocks; Android uses only block
# 8), since the bite that ends a run is a power-off reset and DRAM's copies rarely survive it (m4-ios27-b-rb). XNU writes it
# (Sdm845UfsProbe.cpp, rebootPrepare), S9Log zeroes it, and ftest_checkmisc boots UEFI again while it has the magic.

# Each check runs on its own: run a b c stops at the first that returns false, and a check whose last if is false
# does (m4-touch6: the UFS check and the second four markers never ran).
# UFSLOG=1 (unixnu-s9plus/timed-run.sh, an entry with s9datalog=1): the run is also over once XNU has written its log
# to UFS, the first header block of #32 unixnu-data's log area (its last 16 MiB: 0xff000 blocks in, the slots 65
# apart) holding "S9UF". A reset that clears DRAM loses the marker, and the phone then booted UEFI and XNU over
# and over (m3-pdata2, m4-touch4), each boot writing over the log; with this it comes back to Lineage.
if [ "${UFSLOG:-}" = 1 ]; then
	UENV+=('ftest_checkufs=if part start scsi 0 unixnu-data ftest_p; then setexpr ftest_b ${ftest_p} + 0xff000; for ftest_s in 0 41; do setexpr ftest_h ${ftest_b} + ${ftest_s}; if scsi read ${loadaddr} ${ftest_h} 1; then if itest.l *${loadaddr} == 0x46553953; then setenv ftest_seen 1; fi; fi; done; fi')
else
	UENV+=('ftest_checkufs=true')
fi

# Only the S9+: another phone on the Mac (adb) would otherwise look like
# Lineage coming back. ANDROID_SERIAL carries over to card.sh.
if [ -z "${ANDROID_SERIAL:-}" ]; then
	ANDROID_SERIAL=$(adb devices -l | awk '/device:star2qlte/ {print $1; exit}')
	[ -n "$ANDROID_SERIAL" ] || { echo "no S9+ (star2qlte) in adb; start with the phone in Lineage"; exit 1; }
	export ANDROID_SERIAL
fi
in_adb() { [ "$(adb get-state 2>/dev/null)" = device ]; }
in_adb || { echo "start with the phone in Lineage (adb)"; exit 1; }
adb root >/dev/null 2>&1; sleep 3; adb wait-for-device
adb shell "mkdir -p $DIR" &&
	adb push "$IMG" $DIR/uefi.img >/dev/null &&
	adb push "$DTB" $DIR/uefi.dtb >/dev/null || { echo "push failed"; exit 1; }
TMP=$(mktemp)
printf '%s\n' "${UENV[@]}" > "$TMP"
adb push "$TMP" $ENV >/dev/null || { echo "couldn't write $ENV"; exit 1; }
rm -f "$TMP"
adb shell "sha256sum $DIR/uefi.img"; shasum -a 256 "$IMG"

if [ -n "${REFIND:-}" ]; then
	# Without the default, rEFInd would run S9Diag, not the test: stop, and
	# take the override back off
	if ! out=$("$S/card.sh" default "$REFIND" 2>&1); then
		echo "$out"; echo "couldn't set rEFInd's default; not rebooting"
		adb shell "rm $ENV; rm -r $DIR"; exit 1
	fi
	echo "$out" | tail -1
	# The run's token for S9Log (see ftest_checkesp above); without it the run still has the DRAM markers
	TOK=$(mktemp -d)
	mkdir -p "$TOK/EFI/UniXNU"
	m=$((MAGIC))
	printf "$(printf '\\x%02x\\x%02x\\x%02x\\x%02x' $((m & 255)) $((m >> 8 & 255)) $((m >> 16 & 255)) $((m >> 24 & 255)))" > "$TOK/EFI/UniXNU/run.token"
	"$S/card.sh" put "$TOK" > /dev/null 2>&1 && echo "run token $MAGIC on the card" || echo "couldn't put the run token on the card; DRAM markers only"
	rm -rf "$TOK"
fi
if [ "${OFF:-}" = 1 ]; then adb shell "sync; reboot -p"; else adb reboot; fi
echo "rebooted into UEFI at $(date +%T). Watch the screen; when done, hold Power and Volume Down until it restarts."
for ((t = 0; t < 60; t++)); do in_adb || break; sleep 1; done
# WAIT= seconds to wait for Lineage (default 1800); longer XNU runs (s9wdog) need more
for ((t = 0; t < ${WAIT:-1800}; t++)); do in_adb && break; sleep 1; done
in_adb || { echo "no Lineage after ${WAIT:-1800} s; remove $ENV and $DIR from Lineage later"; exit 1; }
# Until the override is gone, the next restart boots UEFI again. adbd only
# turns root once boot completes (Lineage's "Rooted debugging" setting).
for ((t = 0; t < 120; t++)); do
	[ "$(adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && break; sleep 1
done
for ((t = 0; t < 10; t++)); do
	adb root >/dev/null 2>&1; sleep 3; adb wait-for-device
	adb shell id | grep -q 'uid=0' && break
done
# A request XNU left in misc that no S9Log consumed (UEFI never got that far) would send the next run's start to UEFI
# again; only that block is written, and only when it holds the magic
if [ "$(adb exec-out 'dd if=/dev/block/by-name/misc bs=4096 skip=255 count=1 2>/dev/null | head -c 4')" = S9RB ]; then
	adb shell 'dd if=/dev/zero of=/dev/block/by-name/misc bs=4096 seek=255 count=1 conv=notrunc 2>/dev/null; sync' &&
		echo "cleared a reboot request left in misc's last block"
fi
adb shell "rm $ENV; rm -r $DIR" && echo "back in Lineage; removed $ENV and $DIR" ||
	{ echo "couldn't remove $ENV and $DIR (no root adb?): the next restart boots UEFI again"; exit 1; }
if [ -n "${REFIND:-}" ]; then
	"$S/card.sh" default | tail -1
fi
