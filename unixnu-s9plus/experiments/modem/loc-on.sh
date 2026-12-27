# Drive iOS's screen from the Mac, a picture before each tap, then run gps-ios.sh in the same boot. Opens Location Services in Settings.
#   RW=1 SHELL_SCRIPT=experiments/modem/loc-on.sh USB=1 ENTRY=xnu-ios27-gps CLEAN=0 CODE_RANGES=... ./timed-run.sh <name>
# Each line added to <name>.cmd on the Mac is one step on the phone (s9hid, s9open or s9loc arguments), then a picture <name>-ui-N.png.
# The line "go" runs the test, "end" skips it; 15 minutes without a line also skips it.
: > "$BASE.cmd"; k=0; used=0; t=$(date +%s)
shot() { k=$((k + 1)); note "$(./fb-shot.sh "$BASE-ui-$k.png" 2>&1 | tail -1)"; echo "$k" > "$BASE.ui"; }
step open "$P/s9hid menu; sleep 2; $P/s9open -u 'prefs:root=Privacy&path=LOCATION'"; sleep 12; shot
while ! stopped && [ $(( $(date +%s) - t )) -lt 900 ]; do
	line=$(sed -n "$((used + 1))p" "$BASE.cmd"); [ -n "$line" ] || { sleep 1; continue; }
	used=$((used + 1)); t=$(date +%s)
	case $line in
	go) source "$S/experiments/modem/gps-ios.sh"; break ;;
	end) break ;;
	s9hid\ *|s9open\ *|s9loc\ *) step "ui-$used" "$P/$line"; sleep 4; shot ;;
	*) note "not run: $line" ;;
	esac
done
