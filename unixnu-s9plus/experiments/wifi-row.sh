#!/bin/bash
# Settings' Wi-Fi row on a Data volume that first booted without it: MobileGestalt's cache (one file on #30; approved 2026-12-21) is copied to
# out/mg-cache-backup/, the kernel removes it (Sdm845UfsProbe.cpp, "mgreset"), and iOS starts again and rebuilds it. Beside a timed-run.sh:
#   PAIR=0 WAIT=21600 ENTRY=xnu-ios27-user KEEP=1 CLEAN=0 CODE_RANGES=... USB=1 ./timed-run.sh NAME &   then   experiments/wifi-row.sh NAME
# iOS is left running afterwards, for the user to join a network. Pictures keep Settings' sidebar only: the list of networks has names.
set -uo pipefail
S=$(cd "$(dirname "$0")/.." && pwd); cd "$S"; NAME=${1:?name}; B=out/logs/$NAME; ENTRY=${ENTRY:-xnu-ios27-user}
P=/private/var/s9dev/bin
F=/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.mobilegestaltcache/Library/Caches/com.apple.MobileGestalt.plist
say() { echo "$(date +%T) $*"; }
WAIT=900 ./dev-ssh.sh true || { say "no shell"; exit 1; }
say "shell up"
OLD=$(./dev-ssh.sh "$P/s9sysctl -n debug.s9boot"); [ -n "$OLD" ] || { say "no boot token"; exit 1; }
K=out/mg-cache-backup/com.apple.MobileGestalt.plist-$(date +%F)
./dev-ssh.sh "cat '$F'" > "$K"
want=$(./dev-ssh.sh "wc -c < '$F'" | tr -dc 0-9)
[ -n "$want" ] && [ "$want" -gt 0 ] && [ "$(wc -c < "$K" | tr -dc 0-9)" = "$want" ] && plutil -lint -s "$K" || { say "no good copy of the cache; nothing removed"; exit 1; }
say "copied the cache ($want bytes)"
./dev-ssh.sh "echo 'mgreset $OLD' > /private/var/s9dev/run/mgreset" || exit 1
for i in $(seq 1 30); do grep -aq "s9mgreset:" "$B.klog.txt" 2>/dev/null && break; sleep 2; done
grep -a "s9mgreset:" "$B.klog.txt"
grep -qa "s9mgreset: MobileGestalt's cache removed (0)" "$B.klog.txt" || { say "NOT removed; stopping"; exit 1; }
sleep 4
./dev-ssh.sh --reboot "$ENTRY" || exit 1
T=
for i in $(seq 1 180); do
  T=$(./dev-ssh.sh "$P/s9sysctl -n debug.s9boot" 2>/dev/null); [ -n "$T" ] && [ "$T" != "$OLD" ] && break; T=; sleep 4
done
[ -n "$T" ] || { say "no second boot"; exit 1; }
say "second boot's shell up"
for i in $(seq 1 40); do
  out=$(./dev-ssh.sh "$P/s9hid menu; sleep 2; $P/s9open com.apple.Preferences" 2>&1)
  case $out in *"Preferences opened"*) break;; esac; sleep 5
done
say "Settings: $(echo "$out" | tail -1)"
sleep 45
R=$(mktemp -d); ./fb-shot.sh "$R/full.png" 2>&1 | tail -1 | sed 's/.*png: //'
python3 -I -c 'import sys
from PIL import Image
i=Image.open(sys.argv[1]); i.crop((0,0,int(i.width*0.38),int(i.height*0.45))).save(sys.argv[2])' "$R/full.png" "$B-sidebar.png"
rm -rf "$R"
say "done; iOS is still running"
