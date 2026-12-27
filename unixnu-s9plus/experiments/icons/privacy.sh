# icondump2 (2026-12-19): the icon tiles come back after the cache reset but many have no symbol. With entry xnu-ios27-icondump
# (metal-dump=icon), open Settings' Privacy & Security page, whose icons were never made, so iconservicesagent draws them while the
# plugin dumps its command buffers into the unified log; then copy the icon cache to the Mac (read-only on the phone).
#   SHELL_SCRIPT=experiments/icons/privacy.sh USB=1 ENTRY=xnu-ios27-icondump CLEAN=0 CODE_RANGES=... ./timed-run.sh <name>
# Needs the pairing (PAIR not 0): the dump arrives through the syslog. Its lines alone are kept in <name>.s9dump.txt.
: > "$BASE.s9dump.txt"
tail -n +1 -F "$BASE.syslog.raw" 2>/dev/null | LC_ALL=C /usr/bin/grep -a --line-buffered s9dump > "$BASE.s9dump.txt" &
DUMP_PIPE=$!
# the dump lines have not grown for $1 s (at most $2 s in all)
quiet() {
	local n last=-1 since=$(date +%s) t0=$(date +%s) now
	while ! stopped; do
		n=$(wc -l < "$BASE.s9dump.txt"); now=$(date +%s)
		[ "$n" != "$last" ] && { last=$n; since=$now; }
		[ $((now - since)) -ge "$1" ] && break
		[ $((now - t0)) -ge "$2" ] && break
		sleep 1
	done
	note "dump lines: $(echo $last), quiet $((now - since)) s, after $((now - t0)) s"
}
for i in $(seq 1 40); do
	step open-settings "$P/s9hid menu; sleep 2; $P/s9open com.apple.Preferences"
	grep -q "Preferences opened" "$STEP_OUT" && break
	sleep 5
done
quiet 15 180
note "$(./fb-shot.sh "$BASE-main.png" 2>&1 | tail -1)"
step tap-privacy "$P/s9hid tap 0.18 0.862"
quiet 20 300
note "$(./fb-shot.sh "$BASE-privacy.png" 2>&1 | tail -1)"
C=/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.lsd.iconscache/Library/Caches
./dev-ssh.sh "cd $C && $P/tar cf - com.apple.IconsCache" > "$BASE.iconscache.tar" 2>/dev/null
note "icon cache: $(tar tf "$BASE.iconscache.tar" 2>/dev/null | grep -c isdata) icons"
for p in $(pgrep -P $$ -x tail) $DUMP_PIPE; do kill "$p" 2>/dev/null; done
