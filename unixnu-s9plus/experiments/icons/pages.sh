# icondump3 and icondump4 (2026-12-19): like privacy.sh, with gpu bundle 0063's CPU-side records ("dump cpu:" lines: what the CPU uploads to and
# reads back from each small texture) on pages whose icons were not made yet: Accessibility, then Privacy & Security's lower half.
#   SHELL_SCRIPT=experiments/icons/pages.sh USB=1 ENTRY=xnu-ios27-icondump CLEAN=0 CODE_RANGES=... ./timed-run.sh <name>
: > "$BASE.s9dump.txt"
tail -n +1 -F "$BASE.syslog.raw" 2>/dev/null | LC_ALL=C /usr/bin/grep -a --line-buffered s9dump > "$BASE.s9dump.txt" &
DUMP_PIPE=$!
lines() { wc -l < "$BASE.s9dump.txt" | tr -d ' '; }
# From $1 dump lines on: wait for the first new one (at most $2 s), then until none has come for 12 s (at most 240 s more)
drawn() {
	local n last t0=$(date +%s) since now
	while ! stopped && [ "$(lines)" -le "$1" ] && [ $(( $(date +%s) - t0 )) -lt "$2" ]; do sleep 1; done
	last=$(lines); since=$(date +%s); t0=$since
	[ "$last" -le "$1" ] && { note "no new dump lines in $2 s"; return 1; }
	while ! stopped; do
		n=$(lines); now=$(date +%s)
		[ "$n" != "$last" ] && { last=$n; since=$now; }
		[ $((now - since)) -ge 12 ] || [ $((now - t0)) -ge 240 ] && break
		sleep 1
	done
	note "dump lines $1 -> $last in $((now - t0)) s"
}
for i in $(seq 1 40); do
	step open-settings "$P/s9hid menu; sleep 2; $P/s9open com.apple.Preferences"
	grep -q "Preferences opened" "$STEP_OUT" && break
	sleep 5
done
# the syslog has to be running, and Settings up, before the taps
for i in $(seq 1 60); do [ -s "$BASE.syslog.raw" ] && break; stopped && break; sleep 1; done
drawn 0 45
# a page whose rows were never drawn: $1 its name, $2 where it is in the sidebar, then down to its end
page() {
	n=$(lines); step "tap-$1" "$P/s9hid tap 0.18 $2"; drawn "$n" 40
	for k in 1 2 3; do
		n=$(lines); step "down-$1-$k" "$P/s9hid swipe 0.7 0.85 0.7 0.15; sleep 1; $P/s9hid swipe 0.7 0.85 0.7 0.15"; drawn "$n" 15
		note "$(./fb-shot.sh "$BASE-$1-$k.png" 2>&1 | tail -1)"
	done
}
# PAGES: which, as name:place; the default is icondump4's
for p in ${PAGES:-accessibility:0.31 focus:0.715 general:0.275}; do page "${p%%:*}" "${p##*:}"; done
for p in $(pgrep -P $$ -x tail) $DUMP_PIPE; do kill "$p" 2>/dev/null; done
