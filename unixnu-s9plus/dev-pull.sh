#!/bin/bash
# During a USB run (timed-run.sh USB=1), copy the crash reports this boot wrote, over the debug shell (dev-ssh.sh; no pairing
# needed), into <name>.crash/ every PULL_EVERY s (default 30), until <name>.stop exists or PULL_SECONDS (default 2400) pass.
#   unixnu-s9plus/dev-pull.sh out/logs/<name>
# "This boot" is newer than /private/var/s9dev/run/dropbear.pid, which s9devd's dropbear writes as it starts, early in the boot.
# Reports come from /var/mobile/Library/Logs/CrashReporter and /var/root/Library/Logs/CrashReporter (with subdirectories:
# Retired, panics). Long hex strings (the UDID, crashReporterKey) and UUIDs are masked in what is kept.
# <name>.flush (timed-run.sh, before it ends the run early) asks for one more pull at once; <name>.flushed-dev-pull says it's done.
S=$(cd "$(dirname "$0")" && pwd)
BASE=$1
RAW=$BASE.crash.ssh
OUT=$BASE.crash
END=$(( $(date +%s) + ${PULL_SECONDS:-2400} ))
mask() { sed -E -e 's/[0-9A-Fa-f]{16,}/<hex>/g' -e 's/[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}/<uuid>/g'; }
LIST='P=/private/var/s9dev/bin; cd /private/var && $P/find mobile/Library/Logs/CrashReporter root/Library/Logs/CrashReporter -type f -newer /private/var/s9dev/run/dropbear.pid -print0 2>/dev/null | $P/xargs -0 -r $P/tar cf -'
mkdir -p "$RAW"
PULLS=0
flush_due() { [ -e "$BASE.flush" ] && [ ! -e "$BASE.flushed-dev-pull" ]; }
while [ "$(date +%s)" -lt "$END" ] && [ ! -e "$BASE.stop" ]; do
	flush=; flush_due && flush=1
	if "$S/dev-ssh.sh" "$LIST" > "$RAW.tar" 2>/dev/null && [ -s "$RAW.tar" ]; then
		tar xf "$RAW.tar" -C "$RAW" 2>/dev/null && PULLS=$((PULLS + 1))
	fi
	[ -n "$flush" ] && touch "$BASE.flushed-dev-pull"
	for _ in $(seq 1 "${PULL_EVERY:-30}"); do [ -e "$BASE.stop" ] || flush_due && break; sleep 1; done
done
rm -f "$RAW.tar"
mkdir -p "$OUT"
(cd "$RAW" && find . -type f) | while IFS= read -r f; do
	g=$(printf '%s' "${f#./}" | mask)
	mkdir -p "$OUT/$(dirname "$g")"
	mask < "$RAW/$f" > "$OUT/$g"
done
echo "$(date +%T) dev-pull: $(find "$RAW" -type f | wc -l | tr -d ' ') crash reports from this boot ($PULLS pulls)" >> "$BASE.pair.txt"
rm -rf "$RAW"
