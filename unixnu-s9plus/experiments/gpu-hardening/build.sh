#!/bin/bash
# build.sh [TRUST_IN]: gputest (arm64, ad hoc, 4K pages, the debug tools' entitlements) and a trust bundle that admits it on top of
# TRUST_IN (the trust bundle your payload is built with; the guide's is the default), in out/gputest-24B156. Then: pin the bundle's SHA-256 in the 24B156 profile, build the payload with --trust-cache it,
# copy gputest to /private/var/s9dev/bin and run it there.
set -euo pipefail
S=$(cd "$(dirname "$0")/../.." && pwd); O=$S/out/gputest-24B156; mkdir -p "$O"
IN=${1:-$S/out/audio-24B156/owner-trust.bundle}
xcrun --sdk iphoneos clang -target arm64-apple-ios17.0 -Os -Wall -Wextra -Wno-unused-parameter "$S/experiments/gpu-hardening/gputest.c" \
	-framework IOKit -framework CoreFoundation -o "$O/gputest"
cat > "$O/entitlements.plist" <<'P'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict><key>com.apple.private.security.no-container</key><true/><key>com.apple.private.security.no-sandbox</key><true/></dict></plist>
P
codesign --force --sign - --pagesize 4096 --identifier org.unixnu.s9dev.gputest --entitlements "$O/entitlements.plist" "$O/gputest"
H=$(codesign --display --verbose=4 "$O/gputest" 2>&1 | sed -n 's/^CDHash=//p')
python3 -I "$S/../UniXNU/scripts/trust-append-module.py" "$IN" "$O/owner-trust.bundle" "$H"
shasum -a 256 "$O/owner-trust.bundle" | cut -d' ' -f1
