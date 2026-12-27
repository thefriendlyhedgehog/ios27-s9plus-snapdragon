#!/bin/bash
# One UniXNU test boot, timed: how long after DarwinBoot's ExitBootServices did the phone reset?
#
#   unixnu-s9plus/timed-run.sh [name]     (log in out/logs/<name>.*, default "run")
#
# Stages the card (card.sh, with ENTRY= as the menu's default for this run: xnu-ios27 unless set), boots once
# through uefi-s9plus/once.sh (REFIND=S9Log, the 21:35 debug image), then reads pmsg: RtLogDxe's log into out/logs/<name>.txt and XNU's console
# (xnu-log.py) into <name>.xnu.txt. The reset time is
#
#   (Lineage's new boot time) - (when the phone left adb for the test) - (RtLogDxe's ExitBootServices
#   time, counted from that reset) - (reset to Lineage's kernel, from ABL's KPI line)
#
# which leaves the time from ExitBootServices to the reset, plus however long Lineage took to shut
# down after adb left. Lineage's boot time is the phone's btime, put on the Mac's clock with the
# offset measured before the run. RtLogDxe's watchdog makes it over 30 s.
#
# USB=1 (for an entry with s9usb=2) also runs the Mac's side through the boot: pair-watch.sh streams idevicesyslog into
# <name>.syslog.txt and copies crash reports into <name>.crash/ every CRASH_EVERY s (default 30), and usb-watch.sh lists the Mac's
# Apple USB devices into <name>.mac-usb.txt. SYSLOG_SECONDS=<s> streams the syslog that long only (a performance run: scroll6
# found diagnosticd at 120-200% of a CPU and afcd near 90% while they stream; CRASH_EVERY=99999 for the latter). PAIR=0
# skips pair-watch.sh (no pairing, syslog or crash copies over lockdown; the debug shell, klog and dev-pull still run): scroll7 found
# both daemons still busy after the stream ended. Both stop when the phone is back in Lineage; the UDID and long hex strings are masked.
# With the debug shell on #30 (out/devroot, entry xnu-ios27), dev-ssh.sh also waits for it and runs SHELL_SCRIPT (default
# dev-probe.sh) on the phone once it answers, into <name>.shell.txt, and dev-pull.sh copies this boot's crash reports over the
# shell into <name>.crash/ every 30 s (no pairing needed; idevicecrashreport adds its copies there too when the Mac is paired).
# A SHELL_SCRIPT under experiments/ is an experiment instead: dev-script.sh runs its steps, each one's output, exit status and
# timing into <name>.script.txt (and .tsv), its pulls into <name>.pull/, read-only unless RW=1.
# Ending early: when an explicit SHELL_SCRIPT finishes, the run ends then instead of at s9wdog. dev-pull.sh and pair-watch.sh
# copy the crash reports once more (<name>.flush), then dev-ssh.sh --end asks the kernel to stop feeding the watchdog, which
# resets the phone into Lineage about 30 s later; the syslog streams until then. Just before --end, dev-clean.sh frees #30's space
# (this boot's crash reports, once copied, the symbol and other caches, earlier boots' logd files; CLEAN=0 skips it). KEEP=1 keeps the full s9wdog window (hands-on
# use of dev-ssh.sh). With no SHELL_SCRIPT (dev-probe.sh) the window is kept unless END=1.
# Don't edit this script, or the ones it starts, while a run is going: bash reads them as it goes (dev1 died of that).
set -euo pipefail
S=$(cd "$(dirname "$0")" && pwd)
NAME=${1:-run}
LOGS=$S/out/logs
. "$S/serial.sh"
SERIAL=$ANDROID_SERIAL
IMG=${IMG:-out/Mu-star2qlte-debug-dsdt.img}
mkdir -p "$LOGS"
a() { adb -s $SERIAL "$@"; }
# (always 0: under set -e a process that had already gone ended the whole script here, m4-ios27-disp3)
reap() { local p; for p in $(pgrep -P "$1"); do reap "$p"; kill "$p" 2>/dev/null || true; done; return 0; }
# WAIT= is once.sh's (how long to wait for Lineage). dev-ssh.sh reads WAIT too, as its retry window, and an inherited one kept
# dev-pull's and klog-watch's calls reconnecting to each new boot for the whole window (m4-ios27-b-rb2): only once.sh gets it.
ONCE_WAIT=${WAIT:-}
unset WAIT

# The run's entry (default xnu-ios27, also the menu's own default for booting by hand) and a 2 s menu (TIMEOUT=) go into the
# card's copy of unixnu.toml only; the by-hand menu goes back on the card once the phone is in Lineage again (card.sh menu)
export ENTRY=${ENTRY:-xnu-ios27}
"$S/card.sh" | grep -E 'kernel[-a-z0-9]*\.macho|pushed|default = '
OFFSET=$(( $(a shell date +%s | tr -d '\r') - $(date +%s) ))
echo "phone clock - Mac clock: $OFFSET s"

# Once the shell script is done: one more crash pull by dev-pull.sh and (when it streams) pair-watch.sh, then dev-ssh.sh --end
end_run() {
	local base=$LOGS/$NAME ok
	while kill -0 "$SHELL_PID" 2>/dev/null; do sleep 2; done
	[ -e "$base.stop" ] && return 0
	echo "$(date +%T) end: $(basename "$SHELL_SCRIPT") is done; the last crash pulls, then ending the run" | tee -a "$base.pair.txt"
	touch "$base.flush"
	for _ in $(seq 1 120); do
		ok=1
		kill -0 "$DEV_PULL" 2>/dev/null && [ ! -e "$base.flushed-dev-pull" ] && ok=
		kill -0 "$PAIR_WATCH" 2>/dev/null && grep -q 'idevicesyslog until' "$base.pair.txt" 2>/dev/null &&
			[ ! -e "$base.flushed-pair-watch" ] && ok=
		[ -n "$ok" ] && break
		sleep 1
	done
	# #30's space (docs/ios26-27.md, "Plan: space on #30"): this boot's crash reports, now copied, and the caches; CLEAN=0 skips it
	[ "${CLEAN:-1}" = 1 ] && "$S/dev-clean.sh" "$base"
	echo "$(date +%T) end: $(WAIT=60 "$S/dev-ssh.sh" --end 2>&1 | tail -1)" | tee -a "$base.pair.txt"
}
T_DOWN=
SHELL_PID=
PAIR_WATCH=
END_EARLY=0
USB_PIDS=
DEV_PULL=
if [ "${USB:-0}" = 1 ]; then
	rm -rf "$LOGS/$NAME.crash" "$LOGS/$NAME.stop" "$LOGS/$NAME.pair.txt" "$LOGS/$NAME.mac-usb.txt" "$LOGS/$NAME.flush" \
		"$LOGS/$NAME.flushed-dev-pull" "$LOGS/$NAME.flushed-pair-watch"
	PAIR_WATCH=
	if [ "${PAIR:-1}" = 1 ]; then
		SECONDS_MAX=${USB_SECONDS:-2400} SYSLOG_SECONDS=${SYSLOG_SECONDS:-0} CRASH_EVERY=${CRASH_EVERY:-30} "$S/pair-watch.sh" "$LOGS/$NAME" &
		USB_PIDS=$!
		PAIR_WATCH=$!
	fi
	SECONDS_MAX=${USB_SECONDS:-2400} "$S/usb-watch.sh" "$LOGS/$NAME.mac-usb.txt" &
	USB_PIDS="$USB_PIDS $!"
	if [ -f "$S/out/devroot-24B156/ssh/id_ed25519" ] || [ -f "$S/out/devroot/ssh/id_ed25519" ]; then
		END_EARLY=${END:-$([ -n "${SHELL_SCRIPT:-}" ] && echo 1 || echo 0)}
		[ "${KEEP:-0}" = 1 ] && END_EARLY=0
		SHELL_SCRIPT=$(cd "$(dirname "${SHELL_SCRIPT:-$S/dev-probe.sh}")" && pwd)/$(basename "${SHELL_SCRIPT:-dev-probe.sh}")
		rm -rf "$LOGS/$NAME.script.txt" "$LOGS/$NAME.script.tsv" "$LOGS/$NAME.pull"
		if [[ $SHELL_SCRIPT == "$S/experiments/"* ]]; then
			# an experiment (dev-script.sh): steps into <name>.script.txt, pulls into <name>.pull/, its progress into <name>.shell.txt
			WAIT=${USB_SECONDS:-2400} "$S/dev-script.sh" "$SHELL_SCRIPT" "$LOGS/$NAME" > "$LOGS/$NAME.shell.txt" 2>&1 &
		else
			# STAMP=1: each line of the script's output starts with the Mac's clock as it arrived (boot-timeline.py)
			if [ "${STAMP:-0}" = 1 ]; then
				{ WAIT=${USB_SECONDS:-2400} "$S/dev-ssh.sh" /private/var/s9dev/bin/bash -s < "$SHELL_SCRIPT" 2>&1 |
					perl -MTime::HiRes=time -ne '$|=1; printf "%.3f %s", time, $_' > "$LOGS/$NAME.shell.txt"; } &
			else
				WAIT=${USB_SECONDS:-2400} "$S/dev-ssh.sh" /private/var/s9dev/bin/bash -s < "$SHELL_SCRIPT" \
					> "$LOGS/$NAME.shell.txt" 2>&1 &
			fi
		fi
		SHELL_PID=$!
		USB_PIDS="$USB_PIDS $!"
		PULL_SECONDS=${USB_SECONDS:-2400} "$S/dev-pull.sh" "$LOGS/$NAME" &
		DEV_PULL=$!
		# the kernel's console, live, over the shell (s9klog; KLOG=0 skips it): <name>.klog.txt
		if [ "${KLOG:-1}" = 1 ]; then
			SECONDS_MAX=${USB_SECONDS:-2400} "$S/klog-watch.sh" "$LOGS/$NAME" &
			USB_PIDS="$USB_PIDS $!"
		fi
		if [ "$END_EARLY" = 1 ]; then
			end_run &
			USB_PIDS="$USB_PIDS $!"
		fi
	fi
	echo "USB: pair-watch.sh, usb-watch.sh and the shell probe started (pids $USB_PIDS)"
fi
cd "$S/../uefi-s9plus"
while IFS= read -r line; do
	echo "$line"
	# once.sh reboots right after setting rEFInd's default; wait for the phone to leave adb then
	if [[ $line == default_selection* ]] && [ -z "$T_DOWN" ]; then
		while [ "$(a get-state 2>/dev/null)" = device ]; do sleep 0.2; done
		T_DOWN=$(date +%s)
		echo "left adb at $(date -r "$T_DOWN" +%T) (epoch $T_DOWN)"
	fi
done < <(WAIT=${ONCE_WAIT:-1800} REFIND=S9Log ANDROID_SERIAL=$SERIAL ./once.sh "$IMG" 2>&1 | grep --line-buffered -v -i wifi)

for i in $(seq 1 30); do a shell id 2>/dev/null | grep -q uid=0 && break; sleep 2; done
if [ -n "$USB_PIDS" ]; then
	touch "$LOGS/$NAME.stop"
	set -- $USB_PIDS
	# pair-watch.sh ends at <name>.stop after its last crash pull; with PAIR=0 the first pid is usb-watch.sh, which runs out its
	# SECONDS_MAX (scroll8/9 waited 40 min), so it is reaped with the rest
	if [ -n "$PAIR_WATCH" ]; then wait "$1" 2>/dev/null || true; shift; fi
	[ -n "$DEV_PULL" ] && { wait "$DEV_PULL" 2>/dev/null || true; }
	# Each watcher with its whole subtree: a $(...) subshell running dev-ssh.sh outlived klog-watch.sh and kept retrying after
	# m4-ios27-disp1 (bash defers a trap until such a child returns, so the watchers can't do this themselves)
	for p in "$@"; do reap "$p"; kill "$p" 2>/dev/null || true; done
	rm -f "$LOGS/$NAME.stop" "$LOGS/$NAME.flush" "$LOGS/$NAME.flushed-dev-pull" "$LOGS/$NAME.flushed-pair-watch"
	[ -f "$LOGS/$NAME.shell.txt" ] && echo "shell: $(wc -l < "$LOGS/$NAME.shell.txt" | tr -d ' ') lines in $NAME.shell.txt"
	[ -f "$LOGS/$NAME.klog.txt" ] && echo "kernel log over USB: $(wc -c < "$LOGS/$NAME.klog.txt" | tr -d ' ') bytes in $NAME.klog.txt"
	[ -f "$LOGS/$NAME.script.tsv" ] && echo "experiment: $(( $(wc -l < "$LOGS/$NAME.script.tsv") - 1 )) steps in $NAME.script.txt"
	echo "USB: $(tail -3 "$LOGS/$NAME.pair.txt" | tr '\n' ' ')"
fi
a exec-out cat /sys/fs/pstore/pmsg-ramoops-0 > "$LOGS/$NAME.pmsg"
python3 -I "$S/xnu-log.py" "$LOGS/$NAME.pmsg" "$LOGS/$NAME.txt" > "$LOGS/$NAME.xnu.txt" 2>&1 || true
# once.sh's ftest_pmsg leaves "S9FX" in the header's padding (file offset 0xf4) when the reset had damaged the header
# and U-Boot rewrote it; Linux's own verdict on the zone is in dmesg.
[ "$(dd if="$LOGS/$NAME.pmsg" bs=1 skip=244 count=4 2>/dev/null)" = S9FX ] &&
	echo "pmsg: the reset damaged its header; U-Boot rewrote it, so the data is whatever DRAM kept"
echo "ramoops: $(a shell dmesg | grep -iE 'persistent_ram|ramoops' | grep -viE 'wifi|wpa_supplicant|SSID|BSSID' | head -8 | tr -d '\r' | tr '\n' ';')"
python3 -I "$S/box-decode.py" "$LOGS/$NAME.pmsg" -n 3 2>&1 | head -6 || true
BTIME=$(a shell grep btime /proc/stat | tr -d '\r' | cut -d' ' -f2)
# Reset to Lineage's kernel start, in 32768 Hz ticks: ABL's KPI line (about 9.5 s)
MPM=$(a shell dmesg | grep -o 'Kernel MPM timestamp = [0-9]*' | head -1 | awk '{print $NF}' || true)
# (|| true: a decayed bit in pmsg can garble the line, root81; the card still goes back, and "no timing" says so below).
# When the Success line is garbled ("ExitBootS%rvices", root83), its "ExitBootServices called" line, about 15 ms before, stands in.
EBS_MS=$(grep -a 'ExitBootServices -> Success' "$LOGS/$NAME.txt" | tail -1 | awk '{print $1}' || true)
[ -n "$EBS_MS" ] || EBS_MS=$(grep -a 'ExitBootServices called' "$LOGS/$NAME.txt" | tail -1 | awk '{print $1}' || true)
ANDROID_SERIAL=$SERIAL ./card.sh default | tail -1
echo "UniXNU's menu back to the by-hand one: $("$S/card.sh" menu 2>&1 | head -1)"

echo "markers: $(grep -a -o -E 'S9X[0-9]' "$LOGS/$NAME.pmsg" | sort -u | tr '\n' ' ')"
echo "XNU's console ($LOGS/$NAME.xnu.txt), last lines:"
tail -n 15 "$LOGS/$NAME.xnu.txt"
[ -n "$T_DOWN" ] && [ -n "$EBS_MS" ] && [ -n "$MPM" ] ||
	{ echo "no timing (left adb: ${T_DOWN:-?}, ExitBootServices: ${EBS_MS:-?}, MPM: ${MPM:-?})"; exit 1; }
BOOT_MS=$(( (BTIME - OFFSET - T_DOWN) * 1000 ))
KSTART_MS=$(( MPM * 1000 / 32768 ))
echo "left adb -> Lineage's kernel: $BOOT_MS ms; ExitBootServices at $EBS_MS ms and Lineage's kernel at $KSTART_MS ms after their resets"
echo "reset after ExitBootServices, plus Lineage's shutdown after adb left: $(( BOOT_MS - EBS_MS - KSTART_MS )) ms, +-1 s (watchdog: over 30000)"
