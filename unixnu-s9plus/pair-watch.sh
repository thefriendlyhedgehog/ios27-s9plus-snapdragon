#!/bin/bash
# The Mac's side of a USB run (HANDOFF "USB to the Mac", stages 4 and 5), with libimobiledevice (brew install libimobiledevice):
# waits for usbmuxd to list the phone, from PAIR_DELAY s (default 120) after it
# appears (at once when pair-sync.py had the canonical record to give) checks for an existing pairing (validate) and otherwise asks it to pair every 5 s (lockdownd shows "Trust This Computer?" until someone taps Trust), then validates the pairing, logs a few ideviceinfo keys and runs idevicesyslog into
# <name>.syslog.txt. Crash reports are copied with idevicecrashreport into <name>.crash/ every CRASH_EVERY s (default 60) and once
# more at the end, kept on the phone (-k). Gives up waiting for the device after SECONDS_MAX (default 900).
#
#   unixnu-s9plus/pair-watch.sh out/logs/<name>
#
# SYSLOG_SECONDS (default 180) is how long the stream runs; 0 runs it until <name>.stop exists (timed-run.sh USB=1 makes that file
# when the phone is back in Lineage) or for SECONDS_MAX more. idevicesyslog is restarted if it exits (the device left and came back).
# The device's UDID, and any long hex string, is masked in everything written, crash reports included.
BASE=$1
S=$(cd "$(dirname "$0")" && pwd)
END=$(( $(date +%s) + ${SECONDS_MAX:-900} ))
LOG=$BASE.pair.txt
CRASH=$BASE.crash
U=
UDIDS=
# Wi-Fi (join3): rapportd logs MAC addresses and the kernel logs packets' IP addresses once s9wl0 is up, so those are masked too
# (MACs first, then IPv6 with three or more colons, which a time of day doesn't have, then dotted quads)
mask() { sed -E -e "${UDIDS:+s/($UDIDS)/<udid>/g}" -e 's/[0-9A-Fa-f]{16,}/<hex>/g' -e 's/[0-9A-F]{8}-[0-9A-F]{16}/<udid>/g' \
	-e 's/([0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}/<mac>/g' -e 's/([0-9A-Fa-f]{0,4}:){3,7}[0-9A-Fa-f]{1,4}/<ip6>/g' \
	-e 's/[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}/<ip>/g'; }
say() { echo "$(date +%T) $*" | mask >> "$LOG"; }
# m5-pair1: the UDID usbmuxd lists changes about a minute after the device appears; every one seen is masked
# pair1: the UDID is forty f's and libusbmuxd swaps its last 8 digits for usbmuxd's device number, new at every attach, so each new
# name gets the canonical pair record first (pair-sync.py; SYNCED is 1 when it had one to give)
SYNCED=
udid() {
	U=$(idevice_id -l 2>/dev/null | head -1)
	if [ -n "$U" ] && ! [[ "|$UDIDS|" == *"|$U|"* ]]; then
		UDIDS=${UDIDS:+$UDIDS|}$U
		out=$(python3 -I "$S/pair-sync.py" 2>&1); rc=$?
		say "$out"
		[ "$rc" = 0 ] && SYNCED=1
	fi
	[ -n "$U" ]
}
stopped() { [ -e "$BASE.stop" ]; }
crash_pull() {
	udid || return 0
	mkdir -p "$CRASH.raw"
	idevicecrashreport -u "$U" -k -e "$CRASH.raw" > "$CRASH.raw/.last.txt" 2>&1
}
# The crash reports, masked, as <name>.crash/<file> (names with the UDID or long hex in them are masked too)
crash_mask() {
	[ -d "$CRASH.raw" ] || return 0
	mkdir -p "$CRASH"
	(cd "$CRASH.raw" && find . -type f ! -name .last.txt) | while IFS= read -r f; do
		g=$(printf '%s' "$f" | mask)
		mkdir -p "$CRASH/$(dirname "$g")"
		if file -b --mime "$CRASH.raw/$f" | grep -q '^text/\|application/json'; then
			mask < "$CRASH.raw/$f" > "$CRASH/$g"
		else
			cp "$CRASH.raw/$f" "$CRASH/$g"
		fi
	done
	mask < "$CRASH.raw/.last.txt" > "$CRASH/idevicecrashreport.txt" 2>/dev/null
	rm -rf "$CRASH.raw"
	say "crash reports: $(find "$CRASH" -type f ! -name idevicecrashreport.txt | wc -l | tr -d ' ') files in $(basename "$CRASH")/"
}

say "waiting for usbmuxd to list the device"
while [ "$(date +%s)" -lt "$END" ] && ! stopped; do
	udid && break
	sleep 2
done
[ -n "$U" ] || { say "no device"; exit 1; }
say "usbmuxd lists the device"
# The device's public key, for a pair record made on the Mac (docs/ios26-27.md, "Plan: pairing without a tap"). An unpaired
# lockdown query answers it; -s keeps libimobiledevice from pairing. Saved as <name>.devicepublickey.plist, never printed.
if [ ! -s "$BASE.devicepublickey.plist" ]; then
	KEND=$(( $(date +%s) + ${KEY_SECONDS:-90} ))
	while [ "$(date +%s)" -lt "$KEND" ] && ! stopped; do
		if udid && ideviceinfo -s -u "$U" -k DevicePublicKey -x > "$BASE.devicepublickey.tmp" 2>/dev/null &&
			grep -q "<data>" "$BASE.devicepublickey.tmp"; then
			mv "$BASE.devicepublickey.tmp" "$BASE.devicepublickey.plist"
			say "device public key: saved ($(wc -c < "$BASE.devicepublickey.plist" | tr -d ' ') bytes, sha256 $(shasum -a 256 "$BASE.devicepublickey.plist" | cut -c1-12))"
			break
		fi
		sleep 5
	done
	rm -f "$BASE.devicepublickey.tmp"
	[ -s "$BASE.devicepublickey.plist" ] || say "device public key: not answered in ${KEY_SECONDS:-90} s"
fi
PAIRED=
# dev1: lockdownd showed the Trust prompt for the first pair request, ~100 s into the boot, and iOS cancelled it 0.8 s later
# ("The notification was cancelled"); from then on lockdownd denied every request until the device left the bus ("Denying pair
# from connection 3 since we're still on that connection"). validate is a pair request too (dev2: it raised the prompt, which was
# cancelled the same way, 87 s into userland), so nothing is asked until PAIR_DELAY s (default 120) after the device appears.
LISTED=$(date +%s)
while [ "$(date +%s)" -lt "$END" ] && ! stopped; do
	udid || { say "the device left usbmuxd"; sleep 2; continue; }
	# with the canonical record in place lockdownd starts a session at once, so validate now; without one, wait PAIR_DELAY
	if [ -z "$SYNCED" ] && [ "$(( $(date +%s) - LISTED ))" -lt "${PAIR_DELAY:-120}" ]; then sleep 5; continue; fi
	out=$(idevicepair -u "$U" validate 2>&1)
	case $out in SUCCESS*) say "validate: $out"; PAIRED=1; break ;; esac
	if [ -n "$SYNCED" ]; then
		say "validate with the canonical record: $out"
		SYNCED=
		continue
	fi
	out=$(idevicepair -u "$U" pair 2>&1)
	say "pair: $out"
	case $out in SUCCESS*) PAIRED=1; say "$(python3 -I "$S/pair-sync.py" adopt 2>&1)"; break ;; esac
	sleep 5
done
[ -n "$PAIRED" ] || { say "not paired"; exit 1; }
say "validate: $(idevicepair -u "$U" validate 2>&1)"
for k in ProductType ProductVersion BuildVersion DeviceClass HardwareModel ActivationState PasswordProtected; do
	say "ideviceinfo $k: $(ideviceinfo -u "$U" -k "$k" 2>&1)"
done

SECS=${SYSLOG_SECONDS:-180}
if [ "$SECS" = 0 ]; then
	say "idevicesyslog until $(basename "$BASE").stop"
	SEND=$(( $(date +%s) + ${SECONDS_MAX:-900} ))
else
	say "idevicesyslog for $SECS s"
	SEND=$(( $(date +%s) + SECS ))
fi
# raw output goes to a scratch file first, so $P is idevicesyslog itself; it is masked into <name>.syslog.txt and removed
: > "$BASE.syslog.raw"
P=
NEXT_CRASH=$(( $(date +%s) + ${CRASH_EVERY:-60} ))
STARTS=0
while [ "$(date +%s)" -lt "$SEND" ] && ! stopped; do
	if [ -z "$P" ] || ! kill -0 "$P" 2>/dev/null; then
		if udid; then
			STARTS=$((STARTS + 1))
			[ "$STARTS" -gt 1 ] && echo "=== pair-watch: idevicesyslog restarted $(date +%T)" >> "$BASE.syslog.raw"
			idevicesyslog -u "$U" >> "$BASE.syslog.raw" 2>&1 &
			P=$!
		fi
	fi
	# <name>.flush: timed-run.sh is about to end the run early, so copy the crash reports now; <name>.flushed-pair-watch says done
	if [ -e "$BASE.flush" ] && [ ! -e "$BASE.flushed-pair-watch" ]; then
		crash_pull
		touch "$BASE.flushed-pair-watch"
		NEXT_CRASH=$(( $(date +%s) + ${CRASH_EVERY:-60} ))
	fi
	if [ "$(date +%s)" -ge "$NEXT_CRASH" ]; then
		crash_pull
		NEXT_CRASH=$(( $(date +%s) + ${CRASH_EVERY:-60} ))
	fi
	sleep 2
done
crash_pull
[ -n "$P" ] && { kill "$P" 2>/dev/null; wait "$P" 2>/dev/null; }
mask < "$BASE.syslog.raw" > "$BASE.syslog.txt"; rm -f "$BASE.syslog.raw"
say "syslog lines: $(wc -l < "$BASE.syslog.txt" | tr -d ' ') (idevicesyslog started $STARTS times)"
crash_mask
rm -f "$BASE.stop"
