#!/bin/bash
# Build Mu-Silicium UEFI for the S9+ (star2qlte) and pack it as an Android
# boot image that U-Boot or ABL boots like a kernel.
#
# Runs on the build host. MU= points at a Mu-Silicium checkout (cloned with
# --recursive), VENV= at a Python venv with its pip-requirements.txt.
#   uefi-s9plus/build.sh            RELEASE build
#   TARGET=DEBUG uefi-s9plus/build.sh   log on screen, out/Mu-star2qlte-debug.img
# Output: uefi-s9plus/out/Mu-star2qlte.img
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
MU=${MU:-$HOME/uefi/Mu-Silicium}
VENV=${VENV:-$HOME/uefi/venv}
TARGET=${TARGET:-RELEASE}
DEVICE=star2qlte

# Extra sources, pinned: edk2-platforms' Ext4Pkg (read-only ext4) and
# edk2's RedfishPkg, for Ext4Dxe's BaseUcs2Utf8Lib
fetch() {	# fetch <url> <dir> <commit> <path>: sparse, shallow, one path
	[ "$(git -C "$2" rev-parse HEAD 2>/dev/null)" = "$3" ] && return 0
	rm -rf "$2"; git init -q "$2"
	git -C "$2" remote add origin "$1"
	git -C "$2" sparse-checkout set --no-cone "/$4/*" >/dev/null
	git -C "$2" fetch -q --depth 1 --filter=blob:none origin "$3"
	git -C "$2" checkout -q FETCH_HEAD
}
fetch https://github.com/tianocore/edk2-platforms.git "$MU/Extra/edk2-platforms" \
	0dcb570f7767f3d9e47fb1d00fa22a5aaf982a40 Features/Ext4Pkg
fetch https://github.com/tianocore/edk2.git "$MU/Extra/edk2" \
	850eac1d1932b7e64bc7ba6122df7c9dabf44e81 RedfishPkg
# RedfishPkg.dec names a directory in its jansson submodule, which isn't
# fetched (nothing here uses it)
mkdir -p "$MU/Extra/edk2/RedfishPkg/Library/JsonLib/jansson/src"

# The device package and its configs go into the Mu-Silicium tree
rm -rf "$MU/Platforms/Samsung/${DEVICE}Pkg"
cp -r "$HERE/${DEVICE}Pkg" "$MU/Platforms/Samsung/"
cp "$HERE/$DEVICE.toml" "$MU/Resources/Configs/$DEVICE.toml"
# Our DSDT (AcpiTables/DSDT.asl), compiled with iasl from Lineage's prebuilts
IASL=${IASL:-iasl}
ACPI="$MU/Platforms/Samsung/${DEVICE}Pkg/AcpiTables"
"$IASL" -p "$ACPI/DSDT" "$ACPI/DSDT.asl" >/dev/null ||
	{ "$IASL" -p "$ACPI/DSDT" "$ACPI/DSDT.asl"; exit 1; }
# Appended to the boot image's kernel for ABL; UEFI itself ignores it
cp "$HERE/${DEVICE}Pkg/FdtBlob/sdm845-samsung-star2qlte.dtb" "$MU/Resources/DTBs/$DEVICE.dtb"

# DROP="CcicDxe MuicDxe": leave those drivers out of the image (a test
# build, out/Mu-star2qlte[-debug]-no-<first>.img)
for d in ${DROP:-}; do
	sed -i "/\/$d\.inf/d" "$MU/Platforms/Samsung/${DEVICE}Pkg/Include/"{APRIORI,DXE}.inc
done

# PLATFORMTYPE=WP: tell Qualcomm's binary drivers Windows is booting (their
# OsTypeString), as Mu-Silicium's OnePlus 6 does, instead of "LA" (Linux and
# Android). A test build, out/Mu-star2qlte[-debug]-wp.img
if [ -n "${PLATFORMTYPE:-}" ]; then
	sed -i "s/PcdPlatformType|\"LA\"/PcdPlatformType|\"$PLATFORMTYPE\"/" "$MU/Platforms/Samsung/${DEVICE}Pkg/${DEVICE}.dsc"
	grep -q "PcdPlatformType|\"$PLATFORMTYPE\"" "$MU/Platforms/Samsung/${DEVICE}Pkg/${DEVICE}.dsc" ||
		{ echo "couldn't set PcdPlatformType to $PLATFORMTYPE" >&2; exit 1; }
fi

# ERRATA="PSCI_MEMPROTECT_FAILING ...": Kernel Errata Patcher fixes for
# Windows that NapaliPkg leaves off (HAS_<name>_ERRATA, set by DeviceBuild.py).
# A test build, out/Mu-star2qlte[-debug]-errata.img
export S9_ERRATA="${ERRATA:-}"

# ScaledConsoleDxe is Mu's GraphicsConsoleDxe drawing through ScaledGop.c:
# copy its sources in and wrap the GOP right after it's opened
GC="$MU/Mu_Basecore/MdeModulePkg/Universal/Console/GraphicsConsoleDxe"
SC="$MU/Platforms/Samsung/${DEVICE}Pkg/Drivers/ScaledConsoleDxe"
cp "$GC"/{ComponentName.c,LaffStd.c,GraphicsConsole.c,GraphicsConsole.h} "$SC/"
perl -0pi -e 's/(#include "GraphicsConsole.h"\r?\n)/$1#include "ScaledGop.h"\r\n/;
	s/(\(VOID \*\*\)&Private->GraphicsOutput,.*?goto Error;\r?\n  \}\r?\n)/$1  Private->GraphicsOutput = ScaledGopWrap (Private->GraphicsOutput);\r\n/s' \
	"$SC/GraphicsConsole.c"
if [ "$(grep -c 'ScaledGop' "$SC/GraphicsConsole.c")" != 2 ]; then
	echo "GraphicsConsole.c changed upstream; ScaledConsoleDxe's edit didn't apply" >&2
	exit 1
fi

# MARK=<winload RVA>: RtLogDxe writes a marker over winload's code there at
# ExitBootServices (see RtLogDxe.c). A test build,
# out/Mu-star2qlte[-debug]-mark-<RVA>.img
case "${MARK:-}" in
"") ;;
0x[0-9a-fA-F]*)	printf '#define S9_MARK_RVA  %s\n' "$MARK" > "$MU/Platforms/Samsung/${DEVICE}Pkg/Drivers/RtLogDxe/RtMark.h" ;;
*)	echo "MARK= takes a winload RVA (0x...)" >&2; exit 1 ;;
esac

# WATCHDOG=<seconds>: RtLogDxe arms the watchdog for that long at
# ExitBootServices and leaves it running into the OS (see RtLogDxe.c), for
# test boots of an installed Windows. A test build,
# out/Mu-star2qlte[-debug]-wd<seconds>.img
case "${WATCHDOG:-}" in
"") ;;
[1-9]*[0-9]|[1-9])	printf '#define S9_WATCHDOG_KEEP  %d\n' "$WATCHDOG" > "$MU/Platforms/Samsung/${DEVICE}Pkg/Drivers/RtLogDxe/RtWatchdog.h" ;;
*)	echo "WATCHDOG= takes seconds" >&2; exit 1 ;;
esac

source "$VENV/bin/activate"
export CLANGPDB_AARCH64_PREFIX=aarch64-linux-gnu-
cd "$MU"
python3 build_uefi.py -d "$DEVICE" -r "$TARGET"

# U-Boot's bootm moves only image_size (= the FD size) bytes of the kernel
# when it relocates it, and the boot shim sits in front of the FD, so the
# FD's last bytes (as many as the shim is long) never arrive. They must be
# erase padding.
FD="Build/${DEVICE}Pkg/${TARGET}_CLANGPDB/FV/SILICIUM_UEFI.fd"
SHIM=$(stat -c %s BootShim/BootShim.bin)
if tail -c "$SHIM" "$FD" | tr -d '\377' | grep -q .; then
	echo "The FD's last $SHIM bytes aren't padding; U-Boot would cut them off" >&2
	exit 1
fi

OUT="$HERE/out/Mu-$DEVICE.img"
# DEBUG builds print their log on the screen
[ "$TARGET" = DEBUG ] && OUT="$HERE/out/Mu-$DEVICE-debug.img"
[ -n "${DROP:-}" ] && OUT="${OUT%.img}-no-${DROP%% *}.img"
[ -n "${PLATFORMTYPE:-}" ] && OUT="${OUT%.img}-$(echo "$PLATFORMTYPE" | tr A-Z a-z).img"
[ -n "${ERRATA:-}" ] && OUT="${OUT%.img}-errata.img"
[ -n "${MARK:-}" ] && OUT="${OUT%.img}-mark-$MARK.img"
[ -n "${WATCHDOG:-}" ] && OUT="${OUT%.img}-wd$WATCHDOG.img"
mkdir -p "$HERE/out"
cp "Mu-$DEVICE.img" "$OUT"
# The UEFI Shell (a card's EFI/BOOT/BOOTAA64.EFI), S9Diag, SvamTest, HypProbe and UsbLink
cp "Build/${DEVICE}Pkg/${TARGET}_CLANGPDB/AARCH64/Shell.efi" "$HERE/out/Shell.efi"
cp "Build/${DEVICE}Pkg/${TARGET}_CLANGPDB/AARCH64/S9Diag.efi" "$HERE/out/S9Diag.efi"
cp "Build/${DEVICE}Pkg/${TARGET}_CLANGPDB/AARCH64/SvamTest.efi" "$HERE/out/SvamTest.efi"
cp "Build/${DEVICE}Pkg/${TARGET}_CLANGPDB/AARCH64/HypProbe.efi" "$HERE/out/HypProbe.efi"
cp "Build/${DEVICE}Pkg/${TARGET}_CLANGPDB/AARCH64/UsbLink.efi" "$HERE/out/UsbLink.efi"
sha256sum "$OUT" "$HERE/out/Shell.efi" "$HERE/out/S9Diag.efi" "$HERE/out/SvamTest.efi" "$HERE/out/HypProbe.efi" "$HERE/out/UsbLink.efi"
