#!/bin/bash
# The freezes iOS recorded between two times ("Hang detected" from HangTracer), per app: how many, the total and the longest.
#   experiments/multitask/hangs.sh DIR "2026-12-22 15:30:20" "2026-12-22 15:35:00"
# DIR (under out/logs, private: the log holds names and addresses) keeps the phone's unified log as a .logarchive; UUIDTEXT=DIR2
# reuses another archive's symbols (290 MB). Needs iOS running with its root shell (dev-ssh.sh).
set -eu
cd "$(dirname "$0")/../.."
D=$1; FROM=$2; TO=$3; A=$D/s.logarchive
mkdir -p "$A"
./dev-ssh.sh 'cd /private/var/db/diagnostics && tar cf - $(ls -t Persist/*.tracev3 | head -4) $(ls -t Special/*.tracev3 | head -2) timesync version.plist' 2>/dev/null | tar xf - -C "$A" 2>/dev/null || true
if [ -n "${UUIDTEXT:-}" ]; then
  for u in "$UUIDTEXT"/s.logarchive/[0-9A-F][0-9A-F] "$UUIDTEXT"/s.logarchive/dsc; do [ -e "$A/$(basename "$u")" ] || ln -s "$(cd "$u" && pwd)" "$A/$(basename "$u")"; done
elif [ ! -d "$A/dsc" ]; then
  ./dev-ssh.sh 'cd /private/var/db/uuidtext && tar cf - .' 2>/dev/null | tar xf - -C "$A"
fi
python3 -I "$(dirname "$0")/logarchive-info.py" "$A" 2>/dev/null || python3 -I experiments/multitask/logarchive-info.py "$A"
/usr/bin/log show --info --style compact --archive "$A" --start "$FROM" --end "$TO" > "$D/show.txt" 2>/dev/null
echo "$(wc -l < "$D/show.txt") log lines"
grep -a "Hang detected: " "$D/show.txt" | sed -E 's/^[-0-9]+ ([0-9:.]+) +[A-Za-z]+ +([^[]+)\[.*Hang detected: ([0-9.]+)s.*/\1 \2 \3/' | sort -u -k1.1,1.11 -k2,3 |
  awk '{n[$2]++; s[$2]+=$3; if ($3+0>m[$2]+0) m[$2]=$3; N++; S+=$3} END {for (k in n) printf "%-28s %3d freezes, %6.2f s in all, longest %.2f s\n", k, n[k], s[k], m[k]; printf "%-28s %3d freezes, %6.2f s\n", "ALL", N, S}' | sort -k2 -rn
