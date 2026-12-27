#!/bin/bash
# Build s9fill (experiments/fill/s9fill.cpp) for iOS 27 (arm64e), signed with adrenoprobed's GPU grant, and stage it:
#   out/fill-24B156/root/s9fill            the binary (copy to /private/var/tmp/s9fill on #30: a #30 write, the user's yes first)
#   out/fill-24B156/owner-trust.bundle     the GPU bundle G (default 0045)'s trust bundle plus s9fill's CDHash (pin it, build the payload with it)
#   out/fill-24B156/S9CodeRanges-24B156-fill.bin  the PAC rewriter's manifest: the OS, devtools, the GPU bundle G and s9fill
# Run from unixnu-s9plus with the 24B156 OS and SystemOS images mounted. UniXNU must have built the turnip-smoke shader header.
set -euo pipefail
cd "$(dirname "$0")/../.."
U=../UniXNU
O=out/fill-24B156
G=${G:-out/gpu-24B156-0045}
I=../iOS27-IPSW/24B156
rm -rf "$O"; mkdir -p "$O/root"
SDK=$(xcrun --sdk iphoneos --show-sdk-path)
xcrun clang++ -target arm64e-apple-ios27.0 -isysroot "$SDK" -O2 -g -Wall -Wextra -Werror -Wno-unneeded-internal-declaration -Wno-unused-function -std=c++17 \
  -I "$U/drivers/AdrenoMetal" -I "$U/.cache/mesa-work/include" -I "$U/build/turnip-smoke" \
  experiments/fill/s9fill.cpp -o "$O/root/s9fill"
python3 - "$O/s9fill.entitlements.plist" <<'P'
import plistlib, sys
open(sys.argv[1], 'wb').write(plistlib.dumps({'com.apple.private.security.no-container': True,
                                              'com.apple.security.iokit-user-client-class': ['AGXDeviceUserClient']}))
P
codesign --force --sign - --pagesize 4096 --identifier org.blu-sharky.s9fill --entitlements "$O/s9fill.entitlements.plist" "$O/root/s9fill"
codesign --verify --strict "$O/root/s9fill"
CD=$(codesign --display --verbose=4 "$O/root/s9fill" 2>&1 | sed -n 's/^CDHash=//p')
python3 "$U/scripts/trust-append-module.py" "$G/owner-trust.bundle" "$O/owner-trust.bundle" "$CD"
nice python3 -I UniXNU-star2qlte/scripts/s9-code-ranges.py --output "$O/S9CodeRanges-24B156-fill.bin" --report "$O/code-ranges.json" \
  "$I/os/mnt" "$I/systemos/mnt" out/devtools-24B156/root "$G/root" "$O/root" > "$O/code-ranges.log" 2>&1
echo "s9fill cdhash $CD; trust $(shasum -a 256 "$O/owner-trust.bundle" | cut -d' ' -f1)"
