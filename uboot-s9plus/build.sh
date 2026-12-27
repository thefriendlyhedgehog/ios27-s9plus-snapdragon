#!/opt/homebrew/bin/bash
# Build U-Boot for the Galaxy S9+ (star2qlte) and pack it as a boot.img.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
UBOOT="$HERE/../u-boot"
OUT="$UBOOT/.output"
OSSL=/opt/homebrew/opt/openssl@3

# macOS needs GNU make/sed/coreutils, newer bison and bash for U-Boot's build scripts
export PATH="/opt/homebrew/bin:/opt/homebrew/opt/coreutils/libexec/gnubin:/opt/homebrew/opt/gnu-sed/libexec/gnubin:/opt/homebrew/opt/make/libexec/gnubin:/opt/homebrew/opt/bison/bin:$PATH"
MAKE=(make -C "$UBOOT" O=.output CROSS_COMPILE=aarch64-elf- CONFIG_SHELL=/opt/homebrew/bin/bash
      HOSTCFLAGS="-I$OSSL/include" HOSTLDFLAGS="-L$OSSL/lib")

# DEBUG=1 adds the framebuffer early console plus initcall/probe tracing
FRAGMENTS=(qcom-phone.config star2qlte.config)
CHECKS=(PANIC_HANG)
if [ "${DEBUG:-0}" = 1 ]; then
	FRAGMENTS+=(star2qlte-debug.config)
	CHECKS+=(DEBUG_UART_FB)
fi

# Reconfigure every time so fragment edits and DEBUG= switches take effect
"${MAKE[@]}" qcom_defconfig "${FRAGMENTS[@]}" > /dev/null
# merge_config.sh fails silently under macOS bash 3.2; without the phone
# fragment U-Boot panics on "no serial" and resets instead of hanging
for c in "${CHECKS[@]}"; do
	grep -q "^CONFIG_$c=y" "$OUT/.config" || { echo "config fragment not merged (CONFIG_$c)" >&2; exit 1; }
done
grep -q 'star2qlte.env' "$OUT/.config" || { echo "star2qlte.config not merged" >&2; exit 1; }
# First pass builds dtc and the generic image
"${MAKE[@]}" -j"$(sysctl -n hw.ncpu)"

mkdir -p "$HERE/out"
DTS_INC="$UBOOT/dts/upstream"
aarch64-elf-gcc -E -nostdinc -undef -D__DTS__ -x assembler-with-cpp \
	-I "$DTS_INC/src/arm64/qcom" -I "$DTS_INC/include" \
	-o "$HERE/out/star2qlte.dts.tmp" "$HERE/sdm845-samsung-star2qlte.dts"
"$OUT/scripts/dtc/dtc" -q -I dts -O dtb -o "$HERE/out/star2qlte.dtb" "$HERE/out/star2qlte.dts.tmp"
"$OUT/scripts/dtc/dtc" -q -I dts -O dtb -o "$HERE/out/payload_mock.dtb" "$HERE/payload_mock.dts"

# Second pass embeds the S9+ DT as U-Boot's built-in (preferred) FDT
"${MAKE[@]}" EXT_DTB="$HERE/out/star2qlte.dtb" u-boot.bin

gzip -9 -n -c "$OUT/u-boot.bin" > "$HERE/out/u-boot.bin.gz"
cat "$HERE/out/u-boot.bin.gz" "$HERE/out/payload_mock.dtb" > "$HERE/out/u-boot.bin.gz-dtb"

# ABL wants a ramdisk; give it an empty gzipped cpio
(cd "$(mktemp -d)" && echo -n | cpio -o -H newc 2>/dev/null | gzip -9 -n) > "$HERE/out/empty-ramdisk.gz"

# ABL tells Keymaster the OS version and patch level from *this* header, so
# they must match the ROM U-Boot boots. Lower than the ROM's → its keys count
# as rolled back (INVALID_KEY_BLOB, system_server crash loop); higher → keys
# get upgraded and the ROM can no longer boot without U-Boot.
python3 -I "$HERE/mkbootimg_v1.py" \
	--kernel "$HERE/out/u-boot.bin.gz-dtb" \
	--ramdisk "$HERE/out/empty-ramdisk.gz" \
	--os-version "${OS_VERSION:-13.0.0}" \
	--os-patch-level "${OS_PATCH_LEVEL:-2023-09}" \
	-o "$HERE/out/u-boot-star2qlte-boot.img"

ls -l "$HERE/out/u-boot-star2qlte-boot.img"
