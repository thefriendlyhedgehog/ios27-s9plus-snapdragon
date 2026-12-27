#!/bin/bash
# dictation-status.sh check|fix: the keyboard's endless loop with no network (HANDOFF-ios27-usable.md, "The keyboard crawls").
# fix WRITES one iOS preference on the phone (ask its owner first): an empty "Offline Dictation Status" in com.apple.assistant.support, as
# make-p30.sh puts in new images. The old file is kept beside it as .before-dictation-status. RESTART the phone afterwards: SpringBoard
# and others watch their settings through the cfprefsd this replaces, and stop hearing of changes (dark mode stayed light, 2026-12-26).
set -euo pipefail
cd "$(dirname "$0")/../.."
P=/private/var/mobile/Library/Preferences/com.apple.assistant.support.plist
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
pull() { ./dev-ssh.sh "cat $P" > "$T/p.plist"; plutil -lint -s "$T/p.plist"; }
has() { python3 -c 'import plistlib,sys; sys.exit("Offline Dictation Status" not in plistlib.load(open(sys.argv[1],"rb")))' "$T/p.plist"; }
pull
if has; then echo "the record is there"; exit 0; fi
echo "the record is missing"
[ "${1:-check}" = fix ] || exit 0
python3 - "$T/p.plist" <<'PY'
import plistlib, sys
d = plistlib.load(open(sys.argv[1], 'rb')); d['Offline Dictation Status'] = {}
plistlib.dump(d, open(sys.argv[1], 'wb'), fmt=plistlib.FMT_BINARY)
PY
B64=$(base64 < "$T/p.plist" | tr -d '\n')
# cfprefsd holds the file in memory: replace it, then have launchd start a new cfprefsd. cat > keeps the owner and mode.
./dev-ssh.sh "set -e; cp -p $P $P.before-dictation-status; echo $B64 | base64 -d > $P; ps axo pid,ucomm | grep cfprefsd | while read p n; do kill -9 \$p; done; sleep 3"
pull; has && echo "written: the record is there now. Restart the phone: until then changed settings (dark mode) don't reach SpringBoard"
