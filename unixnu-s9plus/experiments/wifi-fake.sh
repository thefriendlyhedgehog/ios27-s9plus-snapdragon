#!/bin/bash
# Joins the driver's made-up network from Settings, as a person would, with a made-up password (boot entry xnu-ios27-wifi-fake: s9wlfake=7).
# "S9 test" joins without the chip and then has no internet; "S9 mixed" (WPA2 and WPA3) has no access point, so iOS must say "Failed to join".
#
#   experiments/wifi-fake.sh RUN ["S9 test"|"S9 mixed"]     RUN: the timed-run.sh name, for its kernel log
#
# The Wi-Fi page lists the neighbours' networks, so no screenshot is kept: find-text only says where phrases given to it are.
# Afterwards forget "S9 test" in Settings (its info button), or iOS keeps looking for it.
set -u
E=$(cd "$(dirname "$0")" && pwd); S=$(dirname "$E"); P=/private/var/s9dev/bin
RUN=${1:?RUN}; NET=${2:-S9 test}; LOG=$S/out/logs/$RUN.klog.txt
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
swiftc -O -o "$T/find-text" "$E/find-text.swift" 2>/dev/null || { echo "find-text didn't build"; exit 1; }
look() { "$S/fb-shot.sh" "$T/f.png" 1 >/dev/null 2>&1; "$T/find-text" "$T/f.png" "$@"; rm -f "$T/f.png"; }
at() { look "$1" | awk '$1 + 0 > 0 { print $1, $2; exit }'; }
"$S/dev-ssh.sh" "$P/s9hid menu; sleep 2; $P/s9hid menu; sleep 2; $P/s9open com.apple.Preferences" >/dev/null; sleep 9
C=$(at Close); [ -n "$C" ] && "$S/dev-ssh.sh" "$P/s9hid tap $C" >/dev/null && sleep 3   # Low Battery
"$S/dev-ssh.sh" "$P/s9hid tap 0.18 0.198" >/dev/null; sleep 10
C=$(at "$NET"); [ -n "$C" ] || { echo "$NET isn't in the list"; exit 1; }
B=$(($(wc -l < "$LOG") + 1))
"$S/dev-ssh.sh" "$P/s9hid tap $C" >/dev/null; sleep 6
"$S/dev-ssh.sh" "for u in 0x17 0x08 0x16 0x17 0x0e 0x08 0x1c 0x26 0x26 0x28; do $P/s9hid key 7 \$u; sleep 0.3; done" >/dev/null   # testkey99, return
sleep 12
look "$NET" "Failed to join" "No Internet" "Not Connected"
tail -n +$B "$LOG" | LC_ALL=C grep -aE "s9wifi: (station: (join|leav)|net: (join|event))" | cut -c1-200
