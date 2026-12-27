#!/bin/bash
# How many satellites Lineage's own GPS hears (counts and signal strength only, never a position): the comparison for s9mss=7.
#   ANDROID_SERIAL=<serial> experiments/modem/sats/run.sh [seconds]     needs Rooted debugging; ends with adb unroot
# It runs as Android's system account, since Android keeps satellite updates from programs in the background.
set -uo pipefail
cd "$(dirname "$0")"; : "${ANDROID_SERIAL:?set it to the S9+}"; export ANDROID_SERIAL; S=${1:-240}; O=$(mktemp -d)
javac -source 8 -target 8 -nowarn -d "$O" -sourcepath stub:. Sats.java 2>&1 | grep error; d8 --min-api 30 --output "$O" "$O"/Sats*.class 2>/dev/null; zip -qj "$O/sats.jar" "$O/classes.dex" || exit 1
adb root >/dev/null; sleep 1; adb wait-for-device
adb push "$O/sats.jar" /data/local/tmp/sats.jar >/dev/null && adb shell chmod 644 /data/local/tmp/sats.jar &&
  adb shell "CLASSPATH=/data/local/tmp/sats.jar timeout $((S + 20)) app_process /system/bin Sats $S system 2>&1" | grep -E '^[0-9]+ s: '
adb shell rm -f /data/local/tmp/sats.jar; adb unroot >/dev/null 2>&1; sleep 2; adb wait-for-device; echo "uid=$(adb shell id -u)"
