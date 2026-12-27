#!/bin/bash
# The kernel's console, live, while iOS runs (docs/ios26-27.md "B1: the kernel log over USB"): s9klog on the phone reads the ring
# that s9-pmsg-console.patch keeps (sysctl debug.s9con), over the debug shell, into <base>.klog.txt. pmsg stays the record of early
# boot and of panics; this one needs no reboot into Lineage to read, and it isn't cut to 64 KiB.
#
#   unixnu-s9plus/klog-watch.sh out/logs/<name>       (timed-run.sh starts it with USB=1; or by hand while iOS is up)
#   tail -f out/logs/<name>.klog.txt
#
# It waits for the shell, streams, and after a dropped connection (a reboot into iOS again, dev-ssh.sh --reboot ios, included)
# goes on from the last console offset s9klog reported ("@N" on stderr, kept in <name>.klog.off), so nothing is repeated; what
# the ring had dropped by then shows as "== s9klog: N bytes lost ==". A new boot starts its console at 0 again: when s9klog's
# total is below the offset kept, it starts from 0 and writes a "== new boot ==" line. Stops at <name>.stop or SECONDS_MAX
# (default 2400).
S=$(cd "$(dirname "$0")" && pwd)
BASE=$1
[ -n "$BASE" ] || { echo "usage: klog-watch.sh out/logs/<name>" >&2; exit 2; }
OUT=$BASE.klog.txt
OFF=$BASE.klog.off
END=$(( $(date +%s) + ${SECONDS_MAX:-2400} ))
: > "$OUT"
: > "$OFF"
KLOG=/private/var/s9dev/bin/s9klog
from=0
while [ "$(date +%s)" -lt "$END" ] && [ ! -e "$BASE.stop" ]; do
	# the console's total so far on the phone: below our offset means this is a later boot
	total=$(WAIT=$(( END - $(date +%s) )) RETRY=2 "$S/dev-ssh.sh" "$KLOG -t" 2>/dev/null | tr -dc '0-9')
	[ -e "$BASE.stop" ] && break
	if [ -z "$total" ]; then sleep 2; continue; fi
	if [ "$total" -lt "$from" ]; then
		echo "== klog-watch: new boot at $(date +%T) (console at $total, was $from) ==" >> "$OUT"
		from=0
	fi
	"$S/dev-ssh.sh" "$KLOG -f -o -s $from" >> "$OUT" 2>> "$OFF"
	last=$(grep -a '^@[0-9]*$' "$OFF" | tail -n 1 | tr -d '@')
	[ -n "$last" ] && from=$last
	[ -e "$BASE.stop" ] || echo "== klog-watch: connection ended at $(date +%T), console offset $from ==" >> "$OUT"
	sleep 2
done
