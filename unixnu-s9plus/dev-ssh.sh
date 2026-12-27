#!/bin/bash
# A root shell on the iOS running on the S9+, from the Mac, over USB (HANDOFF "The debug loop"):
#
#   unixnu-s9plus/dev-ssh.sh                       interactive bash as root
#   unixnu-s9plus/dev-ssh.sh 'ls -la /var/mobile'  one command; its output and exit status come back
#   unixnu-s9plus/dev-ssh.sh 'cat /var/root/x' > x         read a file (binary safe)
#   unixnu-s9plus/dev-ssh.sh 'cat > /var/root/x' < x       write one
#   WAIT=600 unixnu-s9plus/dev-ssh.sh true         keep trying for up to 600 s (until the shell is up), then run it
#   unixnu-s9plus/dev-ssh.sh --end                 end the run now: the kernel stops feeding s9wdog within 2 s and the watchdog
#                                                  resets the phone back to Lineage about 30 s later (HANDOFF "Ending a run")
#   unixnu-s9plus/dev-ssh.sh --reboot WHAT         the same, into WHAT: lineage; ios (UniXNU's run default again, no Lineage in
#                                                  between); menu (UniXNU's menu, 300 s, for one boot); or an entry id, for one
#                                                  boot (Sdm845UfsProbe.cpp rebootAsked, S9Log.c RebootRequest). Within a
#                                                  timed-run.sh run (its U-Boot script and rEFInd default) only; WAIT=600
#                                                  dev-ssh.sh true then waits for the next shell
#   unixnu-s9plus/dev-ssh.sh --save-wifi           over USB: keep the phone's Wi-Fi lease address (/private/var/s9dev/run/wifi.addr,
#                                                  written by Sdm845Wifi.cpp) in out/devroot-24B156/wifi.addr, mode 600; not printed
#   WIFI=1 unixnu-s9plus/dev-ssh.sh ...            the same shell over Wi-Fi, to that address on port 22 (s9devd runs a second
#                                                  dropbear there once the lease is up): no cable, no iproxy (HANDOFF "Wi-Fi")
#
# --end writes "end <this boot's token>" (sysctl debug.s9boot) to /private/var/s9dev/run/end, and --reboot "WHAT <token>" to
# run/reboot; the kernel (Sdm845UfsProbe.cpp, endAsked/rebootAsked) honours only this boot's token, so a file left on #32 never
# ends a later boot. (Until 2026-12-03 it went by mtimes, which misfired in slow boots and ended them at ~54 s.)
# The phone runs dropbear on its own 127.0.0.1:22 (s9devd, card entry xnu-dev). usbmuxd reaches the device's loopback without a
# pairing, so this works even when Trust hasn't been tapped. iproxy forwards the Mac's 127.0.0.1:$PORT (default 2222) to it; it is
# started here if nothing listens there yet, and left running. The key is out/devroot-24B156/ssh/id_ed25519 (build-devroot-ios.py). The
# host key isn't checked (it is made on the phone and lives on #32, which gets reseeded). Plain scp needs -O (no sftp-server):
#   scp -O -P 2222 -i out/devroot-24B156/ssh/id_ed25519 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null root@127.0.0.1:/path .
S=$(cd "$(dirname "$0")" && pwd)
PORT=${PORT:-2222}
# INSTALL.md builds the shell into out/devroot-24B156; an older tree has it in out/devroot
DEVROOT=$S/out/devroot-24B156
[ -f "$DEVROOT/ssh/id_ed25519" ] || DEVROOT=$S/out/devroot
KEY=$DEVROOT/ssh/id_ed25519
[ -f "$KEY" ] || { echo "no $KEY: run UniXNU-star2qlte/scripts/build-devroot-ios.py first" >&2; exit 1; }
ADDR_FILE=$DEVROOT/wifi.addr
if [ "${1:-}" = --save-wifi ]; then
	A=$(WIFI= "$0" 'head -n 1 /private/var/s9dev/run/wifi.addr' 2>/dev/null | tr -d '\r\n ')
	[[ "$A" =~ ^[0-9]{1,3}(\.[0-9]{1,3}){3}$ ]] || { echo "no Wi-Fi lease address on the phone" >&2; exit 1; }
	(umask 077; printf '%s\n' "$A" > "$ADDR_FILE")
	echo "saved the Wi-Fi address in $ADDR_FILE"
	exit 0
fi
if [ -n "${WIFI:-}" ]; then
	HOST=$(head -n 1 "$ADDR_FILE" 2>/dev/null | tr -d '\r\n ')
	[ -n "$HOST" ] || { echo "no $ADDR_FILE: run dev-ssh.sh --save-wifi once over USB" >&2; exit 1; }
	PORT=22
fi
if [ "${1:-}" = --end ]; then
	set -- 'P=/private/var/s9dev/bin; T=$($P/s9sysctl -n debug.s9boot); [ -n "$T" ] || { echo "no debug.s9boot (an older kernel?)"; exit 1; }; echo "end $T" > /private/var/s9dev/run/end && echo "asked to end the run at $($P/date +%T) (phone clock); the watchdog bites within ~30 s"'
elif [ "${1:-}" = --reboot ]; then
	WHAT=${2:-}
	[[ "$WHAT" =~ ^[A-Za-z0-9._-]{1,47}$ ]] || { echo "usage: dev-ssh.sh --reboot lineage|ios|menu|ENTRY" >&2; exit 2; }
	set -- "P=/private/var/s9dev/bin; T=\$(\$P/s9sysctl -n debug.s9boot); [ -n \"\$T\" ] || { echo \"no debug.s9boot (an older kernel?)\"; exit 1; }; echo \"$WHAT \$T\" > /private/var/s9dev/run/reboot && echo \"asked to reboot into $WHAT at \$(\$P/date +%T) (phone clock); the watchdog bites within ~30 s\""
fi
if [ -z "${WIFI:-}" ] && ! nc -z 127.0.0.1 "$PORT" 2>/dev/null; then
	nohup iproxy -s 127.0.0.1 "$PORT:22" > "$DEVROOT/iproxy.log" 2>&1 &
	for _ in 1 2 3 4 5 6 7 8 9 10; do nc -z 127.0.0.1 "$PORT" 2>/dev/null && break; sleep 0.3; done
fi
SSH=(ssh -q -i "$KEY" -p "$PORT" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR
	-o ConnectTimeout=10 -o ServerAliveInterval=15 -o BatchMode=yes)
[ $# -eq 0 ] && SSH+=(-t)
END=$(( $(date +%s) + ${WAIT:-0} ))
while :; do
	"${SSH[@]}" "root@${HOST:-127.0.0.1}" "$@"
	rc=$?
	# 255 is ssh's own failure (no device, no listener yet); anything else is the remote command's status
	[ "$rc" != 255 ] && exit "$rc"
	[ "$(date +%s)" -ge "$END" ] && exit 255
	sleep "${RETRY:-2}"
done
