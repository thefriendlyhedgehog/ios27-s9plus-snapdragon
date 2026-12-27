#!/bin/bash
# Free space on #30 at the end of a run, over the debug shell (docs/ios26-27.md, "Plan: space on #30", step 3):
#   unixnu-s9plus/dev-clean.sh out/logs/<name>
# timed-run.sh calls it in end_run, after dev-pull.sh's last pull (<name>.flushed-dev-pull) and before dev-ssh.sh --end; CLEAN=0
# skips it. #30's container is ~1.2 GB for Data and User together, and a boot takes ~124 MB of it (root80), so without this
# logd hits ENOSPC after a few runs (root79). It removes files only (folders keep their owners and modes), the set root80
# booted fine without:
#   - this boot's crash reports, newer than /private/var/s9dev/run/dropbear.pid, as dev-pull.sh copied them (only when its
#     last pull is done: <name>.flushed-dev-pull)
#   - coresymbolicationd's symbol cache (root/Library/Caches/com.apple.coresymbolicationd; 26 MB in root80, 131 in root79)
#   - logd's tracev3 files from earlier boots (not newer than dropbear.pid; this boot's are open, and idevicesyslog has them)
#   - mobile's Library/Caches, and Biome's and DuetExpertCenter's streams/
# It prints /private/var's free space before and after into <name>.pair.txt. Never touches s9dev/, the keychains, Lockdown or
# the preferences.
set -uo pipefail
S=$(cd "$(dirname "$0")" && pwd)
BASE=$1
CRASH=
[ -e "$BASE.flushed-dev-pull" ] && CRASH=1
REMOTE='export PATH=/private/var/s9dev/bin:$PATH; M=/private/var/s9dev/run/dropbear.pid; V=/private/var
[ -e "$M" ] || { echo "no $M"; exit 1; }
echo "before $(df -k $V | tail -n 1)"
{
	[ "'"$CRASH"'" = 1 ] && find $V/mobile/Library/Logs/CrashReporter $V/root/Library/Logs/CrashReporter -type f -newer $M
	find $V/root/Library/Caches/com.apple.coresymbolicationd -type f
	find $V/db/diagnostics/Persist $V/db/diagnostics/Special $V/db/diagnostics/Signpost -type f -name "*.tracev3" ! -newer $M
	find $V/mobile/Library/Caches $V/mobile/Library/Biome/streams $V/mobile/Library/DuetExpertCenter/streams -type f
} 2>/dev/null | tr "\n" "\0" | xargs -0 -r rm -f -- 2>/dev/null
sync
echo "after $(df -k $V | tail -n 1)"'
RAW=$("$S/dev-ssh.sh" "$REMOTE" 2>&1)
kb() { printf '%s\n' "$RAW" | grep "^$1 " | tail -n 1 | awk '{print $5}'; }
B=$(kb before) A=$(kb after)
if [ -n "$B" ] && [ -n "$A" ]; then
	OUT="/private/var free $((B / 1024)) MB -> $((A / 1024)) MB"
else
	OUT="failed: $(printf '%s' "$RAW" | tail -n 1)"
fi
[ -n "$CRASH" ] && OUT="$OUT, this boot's crash reports included"
echo "$(date +%T) dev-clean: $OUT" >> "$BASE.pair.txt"
echo "dev-clean: $OUT"
