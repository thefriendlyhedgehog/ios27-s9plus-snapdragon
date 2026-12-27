#!/bin/bash
# The Mac's side of a USB run (HANDOFF "USB to the Mac"): every 2 s, the USB devices the Mac sees with Apple's vendor ID
# (0x05ac), or, with ALL=1, every device's name, vendor, product and speed, plus whether usbmuxd lists a device (idevice_id).
# Runs until killed or for SECONDS_MAX (default 900). Serial numbers are left out.
#   unixnu-s9plus/usb-watch.sh out/logs/<name>.mac-usb.txt
OUT=${1:-/dev/stdout}
END=$(( $(date +%s) + ${SECONDS_MAX:-900} ))
while [ "$(date +%s)" -lt "$END" ]; do
	{
		echo "== $(date +%T)"
		ioreg -p IOUSB -l -w0 | awk -v all="${ALL:-0}" '
			/^[ |]*\+-o / { if (name != "" && (all || vid == 1452)) print name, "vid", vid, "pid", pid, "speed", speed; name = $0; sub(/^[ |]*\+-o /, "", name); sub(/  <class.*/, "", name); vid = pid = speed = "" }
			/"idVendor" =/ { vid = $NF + 0 }
			/"idProduct" =/ { pid = $NF + 0 }
			/"Device Speed" =/ { speed = $NF }
			END { if (name != "" && (all || vid == 1452)) print name, "vid", vid, "pid", pid, "speed", speed }'
		command -v idevice_id >/dev/null && idevice_id -l 2>/dev/null | sed 's/^\(....\).*/usbmux: device \1.../'
	} >> "$OUT"
	sleep 2
done
