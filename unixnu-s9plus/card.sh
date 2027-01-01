#!/bin/bash
# Put UniXNU on the S9+'s microSD card ESP (S9ESP), next to rEFInd:
#
#   EFI/UniXNU/S9Log.efi                   what rEFInd starts: the log to pmsg, then UniXNU.efi
#   EFI/UniXNU/UniXNU.efi                  the boot menu
#   EFI/UniXNU/MmuOffTest.efi              is turning the MMU off after ExitBootServices fine here?
#   EFI/UniXNU/unixnu.toml                 card/EFI/UniXNU/unixnu.toml
#   EFI/UniXNU/Drivers/DarwinBoot.efi      the XNU loader
#   EFI/UniXNU/Payloads/kernel-ios27.macho(.adt) the kernel and its ADT, from the payload image
#   EFI/UniXNU/Payloads/kernel-ios27.macho.trustcache, scratch-data-ios27.img
#                                          the trust cache and the ramdisk, when the payload has them
#   EFI/UniXNU/Payloads/HelloPayload.efi   UniXNU's test payload
#
# from UniXNU's package and payload builds (./unixnu build package, ./unixnu build payload in
# S9+/UniXNU) and build.sh here. Copies through uefi-s9plus/card.sh put, over root adb to the
# S9+ only. ENTRY=<id> makes that entry of unixnu.toml the default in the copy on the card only, with a
# TIMEOUT= s countdown (default 2: nobody is there to pick), as timed-run.sh does for its run; the menu kept
# here stays the one for booting by hand (xnu-ios27, 8 s).
#
#   card.sh menu      put only unixnu.toml back on the card as it is here (the by-hand menu), with no
#                     payload copy; timed-run.sh does this at the end of every run
#
# OS=<profile> takes the package and payload of that OS profile's build (default ios-27.2.1-24B156, the only one).
# CODE_RANGES=<manifest> adds the PAC code-range manifest (UniXNU-star2qlte/scripts/s9-code-ranges.py) to the
# ADT on the card as /chosen/s9-code-ranges (scripts/s9-adt-code-ranges.py), where the iOS 27 kernel
# (s9-pac-pagein.patch) reads it. The iOS 27 profile needs it named (CODE_RANGES= for none): it has to match the
# programs on #30, so there is no default.
set -euo pipefail
S=$(cd "$(dirname "$0")" && pwd)
OS=${OS:-ios-27.2.1-24B156}
case "$OS" in
ios-27.2.1-24B156) OUT=$S/../UniXNU/out/star2qlte/$OS/star2qlte-ios27
	# Its own names on the card (entry xnu-ios27); UniXNU.efi and HelloPayload.efi are this build's own package
	# (./unixnu build package --os ios-27.2.1-24B156)
	KERNEL=kernel-ios27.macho ;;
*) OUT=$S/../UniXNU/out/star2qlte/$OS/star2qlte ;;
esac
KERNEL=${KERNEL:-kernel.macho}
PKG=${PKG:-$OUT/package/Build/Out/AARCH64-DEBUG}
PAYLOAD=$OUT/payload/payload.img
STAGE=$S/out/card
# The Fold is often on adb too; uefi-s9plus/card.sh runs plain adb
. "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/serial.sh"

if [ "${1:-}" = menu ]; then
	rm -rf "$STAGE.menu"
	mkdir -p "$STAGE.menu/EFI/UniXNU"
	cp "$S/card/EFI/UniXNU/unixnu.toml" "$STAGE.menu/EFI/UniXNU/"
	grep -E '^(default|timeout) = ' "$STAGE.menu/EFI/UniXNU/unixnu.toml" | tr '\n' ' '; echo
	"$S/../uefi-s9plus/card.sh" put "$STAGE.menu"
	rm -rf "$STAGE.menu"
	exit 0
fi
if [ "$OS" = ios-27.2.1-24B156 ] && [ -z "${CODE_RANGES+set}" ]; then
	echo "set CODE_RANGES= to the manifest that matches the programs on #30 (INSTALL.md, section 5), or CODE_RANGES= for none" >&2
	exit 1
fi
for f in "$PKG/UniXNU.efi" "$PKG/HelloPayload.efi" "$S/out/efi/S9Log.efi" "$S/out/efi/MmuOffTest.efi" "$S/out/efi/DarwinBoot.efi" "$PAYLOAD"; do
	[ -f "$f" ] || { echo "no $f: build it first (see above)" >&2; exit 1; }
done
rm -rf "$STAGE"
mkdir -p "$STAGE/EFI/UniXNU/Payloads" "$STAGE/EFI/UniXNU/Drivers"
cp "$S/out/efi/S9Log.efi" "$S/out/efi/MmuOffTest.efi" "$PKG/UniXNU.efi" "$S/card/EFI/UniXNU/unixnu.toml" "$STAGE/EFI/UniXNU/"
if [ -n "${ENTRY:-}" ]; then
	grep -q "^id = \"$ENTRY\"$" "$STAGE/EFI/UniXNU/unixnu.toml" || { echo "no entry $ENTRY in unixnu.toml" >&2; exit 1; }
	sed -i '' -e "s/^default = .*/default = \"$ENTRY\"/" -e "s/^timeout = .*/timeout = ${TIMEOUT:-2}/" \
		"$STAGE/EFI/UniXNU/unixnu.toml"
elif [ -n "${TIMEOUT:-}" ]; then
	sed -i '' "s/^timeout = .*/timeout = $TIMEOUT/" "$STAGE/EFI/UniXNU/unixnu.toml"
fi
grep -E '^(default|timeout) = ' "$STAGE/EFI/UniXNU/unixnu.toml" | tr '\n' ' '; echo
cp "$S/out/efi/DarwinBoot.efi" "$STAGE/EFI/UniXNU/Drivers/"
cp "$PKG/HelloPayload.efi" "$STAGE/EFI/UniXNU/Payloads/"
# One at a time with the target named: into a directory, mcopy appends "_" to these names
for f in kernel.macho kernel.macho.adt; do
	mcopy -n -i "$PAYLOAD" ::/EFI/UniXNU/Payloads/$f "$STAGE/EFI/UniXNU/Payloads/${f/kernel.macho/$KERNEL}"
done
if [ -n "${CODE_RANGES:-}" ]; then
	python3 "$S/UniXNU-star2qlte/scripts/s9-adt-code-ranges.py" "$STAGE/EFI/UniXNU/Payloads/$KERNEL.adt" "$CODE_RANGES"
fi
# iOS 27's libignition finds Preboot's mount point in apfs's edt_fstab, which comes from the ADT's /filesystems/fstab
if [ "$OS" = ios-27.2.1-24B156 ]; then
	python3 "$S/UniXNU-star2qlte/scripts/s9-adt-fstab.py" "$STAGE/EFI/UniXNU/Payloads/$KERNEL.adt"
fi
# DarwinBoot's own kernel and ADT checks, here: a refusal comes before ExitBootServices, so no watchdog resets the phone and
# it waits on UniXNU's screen for Power and Volume Down (m3-ios27-boot1)
python3 "$S/UniXNU-star2qlte/scripts/check-darwinboot-kernel.py" "$STAGE/EFI/UniXNU/Payloads/$KERNEL" "$STAGE/EFI/UniXNU/Payloads/$KERNEL.adt"
# A payload built with --owner-trust-cache and --data-ramdisk (UniXNU-star2qlte/scripts/make-ramdisk-root.py):
# its ADT then has TrustCache and RAMDisk slots, and DarwinBoot refuses an entry without both files
# and one built with --gpu-addon (UniXNU's make-gpu-addon.py): DarwinBoot hands it to the kernel as /chosen/memory-map/GpuAddon
for f in kernel.macho.trustcache scratch-data.img kernel.macho.gpuaddon; do
	if mdir -i "$PAYLOAD" ::/EFI/UniXNU/Payloads/$f >/dev/null 2>&1; then
		# Named after $KERNEL, as DarwinBoot looks for <kernel>.trustcache and <kernel>.gpuaddon (m4-ios27-root7: a
		# kernel.macho.trustcache beside kernel-ios27.macho made DarwinBoot refuse xnu-ios27, "Compromised Data")
		name=${f/kernel.macho/$KERNEL}
		# The Data ramdisk has no kernel name in it; it goes on the card under $KERNEL's (entry xnu-ios27's initrd)
		if [ "$f" = scratch-data.img ] && [ "$KERNEL" != kernel.macho ]; then name=scratch-data-${KERNEL#kernel-}; name=${name%.macho}.img; fi
		mcopy -n -i "$PAYLOAD" ::/EFI/UniXNU/Payloads/$f "$STAGE/EFI/UniXNU/Payloads/$name"
	fi
done
ls -lR "$STAGE/EFI/UniXNU"
"$S/../uefi-s9plus/card.sh" put "$STAGE"
