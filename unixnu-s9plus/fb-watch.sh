#!/bin/bash
# The panel through a run, hands-off: fb-shot.sh every few seconds, keeping a PNG only when the display's frame count moved, named
# by XNU's uptime. With WAKE=1, two all-black shots in a row with no new frame (the lock screen turned the display off after its
# 6 s idle timeout, m4-ios27-disp1) get a side-button press (s9hid power), as a hand on the phone would.
#
#   unixnu-s9plus/fb-watch.sh out/logs/<name> [INTERVAL] [STEP]     (default every 3 s at step 4: 360 x 740)
#
# Waits for the debug shell, then runs until <name>.stop exists or SECONDS_MAX (default 600). Its log is <name>.fb.txt.
S=$(cd "$(dirname "$0")" && pwd)
BASE=${1:?usage: fb-watch.sh out/logs/<name> [INTERVAL] [STEP]}
INTERVAL=${2:-3}
STEP=${3:-4}
END=$(( $(date +%s) + ${SECONDS_MAX:-600} ))
LOG=$BASE.fb.txt
TMP=$BASE.fb-tmp.png
B=/private/var/s9dev/bin
WAIT=$(( END - $(date +%s) )) "$S/dev-ssh.sh" true || { echo "no shell" >> "$LOG"; exit 1; }
boot=$("$S/dev-ssh.sh" "$B/s9sysctl -n kern.boottime" 2>/dev/null | grep -oE '\{ sec = [0-9]+' | grep -oE '[0-9]+' | head -1)
last=-1 black=0
echo "$(date +%T) watching, every ${INTERVAL} s at step $STEP, wake ${WAKE:-0}" >> "$LOG"
while [ "$(date +%s)" -lt "$END" ] && [ ! -e "$BASE.stop" ]; do
	now=$("$S/dev-ssh.sh" 'date +%s' 2>/dev/null | tr -dc 0-9)
	[ -n "$now" ] && [ -n "$boot" ] || { sleep "$INTERVAL"; continue; }
	line=$("$S/fb-shot.sh" "$TMP" "$STEP" 2>&1 | tail -1) || true
	frame=$(sed -nE 's/.*, frame ([0-9]+).*/\1/p' <<< "$line")
	t=$(( now - boot ))
	if [ -n "$frame" ] && [ "$frame" != "$last" ]; then
		mv "$TMP" "$BASE-shot-${t}s.png"
		echo "$(date +%T) ${t} s: ${line/$TMP/$BASE-shot-${t}s.png}" >> "$LOG"
		last=$frame
	fi
	if [[ $line == *"nothing lit"* ]]; then black=$((black + 1)); else black=0; fi
	if [ "${WAKE:-0}" = 1 ] && [ "$black" -ge 2 ]; then
		echo "$(date +%T) ${t} s: black twice; side button: $("$S/dev-ssh.sh" "$B/s9hid power" 2>&1 | tail -1)" >> "$LOG"
		black=-3   # give the wake a few shots before pressing again
	fi
	sleep "$INTERVAL"
done
rm -f "$TMP"
echo "$(date +%T) done" >> "$LOG"
