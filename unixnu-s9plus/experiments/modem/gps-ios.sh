# Does iOS take places from s9gps? The iOS half alone, with a made-up place (the Empire State Building), so no satellite is needed.
#   RW=1 PUT=1 SHELL_SCRIPT=experiments/modem/gps-ios.sh USB=1 ENTRY=xnu-ios27-gps CLEAN=0 CODE_RANGES=... ./timed-run.sh <name>
# PUT=1 first copies s9gps and s9loc (out/gps-24B156) into /private/var/s9dev/bin: a #30 write, approved 2026-12-19 for this test.
# The payload has to be built with out/gps-24B156/owner-trust.bundle. s9loc is the answer; the Maps pictures go with it (the first
# may be its permission question; Location Services must be on in Settings, and there are no map tiles without a network).
# iOS sets its time zone from the place (gps2 fed Paris, and the phone went to Europe/Paris): TEST_PLACE= one in the phone's own zone.
T=${TEST_PLACE:-40.7484,-73.9857} D=$S/out/gps-24B156/root/bin; R=/private/var/s9dev/run
if [ "${PUT:-0}" = 1 ]; then
	for f in s9gps s9loc; do
		want=$(shasum -a 256 "$D/$f" | cut -d' ' -f1)
		"$S/dev-ssh.sh" "cat > $P/.$f.new" < "$D/$f"
		got=$("$S/dev-ssh.sh" "cat $P/.$f.new" | shasum -a 256 | cut -d' ' -f1)
		if [ "$got" = "$want" ]; then step "put-$f" "chmod 755 $P/.$f.new && chown 0:0 $P/.$f.new && mv -f $P/.$f.new $P/$f && ls -ln $P/$f"
		else step "put-$f" "rm -f $P/.$f.new; echo 'the copy differs, removed'; exit 1"; fi
	done
fi
step state "date +%z; readlink /private/var/db/timezone/localtime; $P/s9gps -r; [ \"\$(id -u)\" = 0 ] && echo root"
step before "$P/s9loc -w 8 $T"
step feed "nohup $P/s9gps -v -t $T >$R/s9gps.txt 2>&1 </dev/null & $P/s9hid menu; sleep 1; $P/s9open com.apple.Maps"
step receive "$P/s9loc -w 60 $T"
note "$(./fb-shot.sh "$BASE-maps-1.png" 2>&1 | tail -1)"
step receive-again "$P/s9loc -w 20 $T; $P/s9loc -w 20 $T"
note "$(./fb-shot.sh "$BASE-maps-2.png" 2>&1 | tail -1)"
step stop "head -4 $R/s9gps.txt; ps -axo pid,comm | while read p c; do case \$c in */s9gps) kill \$p;; esac; done; sleep 2; tail -1 $R/s9gps.txt; echo \"still running: \$(ps -axo comm | grep -c 's9gps\$')\"; rm -f $R/s9gps.txt"
step after "$P/s9loc -w 12 $T; date +%z; readlink /private/var/db/timezone/localtime; $P/s9gps -r"
note "locationd: $(LC_ALL=C grep -ac 'append simulated location' "$BASE.syslog.raw") places taken, $(LC_ALL=C grep -ac 'Sending through simulated location' "$BASE.syslog.raw") passed on, $(LC_ALL=C grep -ac 'unentitled client attempting' "$BASE.syslog.raw") refused"
