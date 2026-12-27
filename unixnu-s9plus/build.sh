#!/bin/bash
# Build S9UniXNUPkg (S9Log and DarwinBoot) into out/efi/, with the edk2 tree and
# CLANGPDB tool links that UniXNU's own package step uses. Run
# ./unixnu build package in S9+/UniXNU once first (the board default, ios-27.2.1-24B156).
set -euo pipefail
S=$(cd "$(dirname "$0")" && pwd)
UNIXNU=$S/../UniXNU
TARGET=${TARGET:-DEBUG}
EDK2=$(ls -d "$UNIXNU"/out/feeds/mu_basecore-* | head -1)
CLANG_BIN=$UNIXNU/out/star2qlte/ios-27.2.1-24B156/star2qlte-ios27/toolchain/
[ -x "$EDK2/BaseTools/Source/C/bin/GenFw" ] && [ -x "${CLANG_BIN}lld-link" ] ||
	{ echo "run ./unixnu build package in $UNIXNU first" >&2; exit 1; }

export WORKSPACE=$S/out
export PACKAGES_PATH=$S:$UNIXNU/package:$UNIXNU/drivers/DarwinBoot:$EDK2
export EDK_TOOLS_PATH=$EDK2/BaseTools
export CONF_PATH=$WORKSPACE/Build/Conf
export PYTHON_COMMAND=python3
export CLANG_BIN
export PATH=$EDK_TOOLS_PATH/BinWrappers/PosixLike:$EDK_TOOLS_PATH/Source/C/bin:$PATH
mkdir -p "$CONF_PATH"
for f in target tools_def build_rule; do
	cp "$EDK_TOOLS_PATH/Conf/$f.template" "$CONF_PATH/$f.txt"
done

build -p S9UniXNUPkg/S9UniXNUPkg.dsc -a AARCH64 -b "$TARGET" -t CLANGPDB -n "$(sysctl -n hw.ncpu)"
mkdir -p "$S/out/efi"
cp "$WORKSPACE/Build/S9UniXNU/${TARGET}_CLANGPDB/AARCH64/S9Log.efi" \
	"$WORKSPACE/Build/S9UniXNU/${TARGET}_CLANGPDB/AARCH64/DarwinBoot.efi" \
	"$WORKSPACE/Build/S9UniXNU/${TARGET}_CLANGPDB/AARCH64/MmuOffTest.efi" "$S/out/efi/"
ls -l "$S/out/efi"
