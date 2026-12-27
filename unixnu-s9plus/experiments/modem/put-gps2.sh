# Install the self-starting GPS helper on #30 (a #30 write: the user's yes first): out/gps2-24B156's s9gps and s9devd.
#   RW=1 SHELL_SCRIPT=experiments/modem/put-gps2.sh USB=1 ENTRY=xnu-ios27-gps CLEAN=0 CODE_RANGES=... ./timed-run.sh <name>
# s9devd also starts the debug shell, so the new one has to prove itself first, beside the old one: it must run, start s9gps and stay up.
# Only then is it renamed over s9devd; the old one stays as s9devd.old. Boot once more afterwards (gps-ios.sh) to see it start by itself.
D=$S/out/gps2-24B156/root/bin; R=/private/var/s9dev; good=1
for f in s9gps s9devd; do
	"$S/dev-ssh.sh" "cat > $P/.$f.new && chmod 755 $P/.$f.new && chown 0:0 $P/.$f.new" < "$D/$f"
	got=$("$S/dev-ssh.sh" "cat $P/.$f.new" | shasum -a 256 | cut -d' ' -f1)
	[ "$got" = "$(shasum -a 256 "$D/$f" | cut -d' ' -f1)" ] || good=0
done
note "copies match the Mac's: $good"
if [ $good = 1 ] && step gps "mv -f $P/.s9gps.new $P/s9gps && $P/s9gps -r"; then
	# its own dropbear can't bind (the old one has the port) and is retried every 5 s: expected here
	step try "n=\$(wc -l < $R/log/s9devd.log); $P/.s9devd.new </dev/null >/dev/null 2>&1 & t=\$!; sleep 12
		tail -n +\$((n + 1)) $R/log/s9devd.log | grep -E 's9devd\\[' | cut -c1-120
		ok=1; kill -0 \$t || ok=0
		tail -n +\$((n + 1)) $R/log/s9devd.log | grep -q 'gps: s9gps start' || ok=0
		ps -axo comm | grep -q 's9gps\$' || ok=0
		ps -axo pid,comm | while read p c; do case \$c in */.s9devd.new|*/s9gps) kill \$p;; esac; done
		echo \"ok \$ok\"; [ \$ok = 1 ]" &&
		step install "cp -p $P/s9devd $P/s9devd.old && mv -f $P/.s9devd.new $P/s9devd && sync; ls -ln $P/s9devd $P/s9devd.old $P/s9gps"
fi
step leftovers "rm -f $P/.s9gps.new $P/.s9devd.new; ls -a $P | grep -c '^\\.s9' "
