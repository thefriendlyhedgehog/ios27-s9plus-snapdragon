# mss14 (2026-12-19): wait in the boot for what the modem's location engine says (Sdm845Slpi.cpp's "s9mss: loc:" lines), then end it.
#   SHELL_SCRIPT=experiments/modem/gps.sh USB=1 ENTRY=xnu-ios27-mss CLEAN=0 CODE_RANGES=... ./timed-run.sh <name>
# LOC_S: seconds to listen after the session starts (default 420); it stops at once when a position report says success.
K="$BASE.klog.txt"; t0=$(date +%s)
while ! stopped && ! grep -aq "s9mss: loc:.*session 1 started" "$K" 2>/dev/null && [ $(( $(date +%s) - t0 )) -lt 400 ]; do sleep 2; done
t1=$(date +%s)
while ! stopped && [ $(( $(date +%s) - t1 )) -lt "${LOC_S:-420}" ]; do grep -aq "s9mss: loc: position report.*success" "$K" && break; sleep 2; done
note "session after $((t1 - t0)) s, listened $(( $(date +%s) - t1 )) s"
