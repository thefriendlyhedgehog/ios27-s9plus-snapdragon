#!/bin/bash
# run.sh's counter, left running with the phone unplugged: counts and signal strength only, never a position.
#   ANDROID_SERIAL=<serial> outside.sh start [seconds]    arm it, then adb unroot. It waits up to 12 h for the cable to be out for 20 s,
#                                                         then counts (default 1800 s; it stops at the first fix)
#   ANDROID_SERIAL=<serial> outside.sh read               print what it wrote, stop it if it still runs, remove its files
set -uo pipefail
cd "$(dirname "$0")"; : "${ANDROID_SERIAL:?set it to the S9+}"; export ANDROID_SERIAL; S=${2:-1800}; T=/data/local/tmp
root() { adb root >/dev/null; sleep 1; adb wait-for-device; [ "$(adb shell id -u | tr -d '\r')" = 0 ] || { echo "no root (Rooted debugging off?)"; exit 1; }; }
unroot() { adb unroot >/dev/null 2>&1; sleep 2; adb wait-for-device; echo "uid=$(adb shell id -u)"; }
case ${1:-} in
start)
  O=$(mktemp -d); javac -source 8 -target 8 -nowarn -d "$O" -sourcepath stub:. Sats.java 2>&1 | grep error; d8 --min-api 30 --output "$O" "$O"/Sats*.class 2>/dev/null; zip -qj "$O/sats.jar" "$O/classes.dex" || exit 1
  # its own cgroup, or init kills it with adbd at adb unroot; a wake lock, or the CPU sleeps once the cable is out
  cat > "$O/sats.sh" <<'P'
G=/sys/fs/cgroup; [ -f $G/cgroup.procs ] || G=/acct
echo $$ > $G/cgroup.procs; echo $$ > /data/local/tmp/sats.pid
trap 'echo s9sats > /sys/power/wake_unlock' EXIT
trap 'exit 1' TERM INT HUP
echo s9sats > /sys/power/wake_lock
n=0; out=0; echo "armed" > /data/local/tmp/sats.txt
while [ $out -lt 10 ]; do
  [ "$(cat /sys/class/power_supply/usb/online)" = 0 ] && out=$((out + 1)) || out=0
  n=$((n + 1)); [ $n -gt 21600 ] && { echo "never unplugged" >> /data/local/tmp/sats.txt; exit 1; }; sleep 2
done
echo "cable out, counting" >> /data/local/tmp/sats.txt
CLASSPATH=/data/local/tmp/sats.jar timeout $(($1 + 30)) app_process /system/bin Sats $1 system >> /data/local/tmp/sats.txt 2>&1
cmd vibrator_manager synced oneshot 1500 >/dev/null 2>&1
echo "counter ended" >> /data/local/tmp/sats.txt
P
  root; adb push "$O/sats.jar" $T/sats.jar >/dev/null; adb push "$O/sats.sh" $T/sats.sh >/dev/null; adb shell "chmod 644 $T/sats.jar"
  adb shell "rm -f $T/sats.txt; setsid nohup sh $T/sats.sh $S </dev/null >/dev/null 2>&1 &"; sleep 4
  echo "wake lock: $(adb shell grep -c s9sats /sys/power/wake_lock)"; unroot ;;
read)
  root; adb shell "grep -E '^[0-9]+ s: |counter ended|armed|cable out|never unplugged' $T/sats.txt"
  adb shell "p=\$(cat $T/sats.pid 2>/dev/null); if [ -n \"\$p\" ] && grep -q sats.sh /proc/\$p/cmdline 2>/dev/null; then for c in \$(pgrep -P \$p); do for d in \$(pgrep -P \$c); do kill \$d; done; kill \$c; done; sleep 1; kill \$p 2>/dev/null; sleep 1; fi
    grep -q s9sats /sys/power/wake_lock && echo s9sats > /sys/power/wake_unlock
    rm -f $T/sats.jar $T/sats.sh $T/sats.pid $T/sats.txt; echo \"left: \$(ls $T | grep -c sats) files, wake lock \$(grep -c s9sats /sys/power/wake_lock)\""; unroot ;;
*) sed -n 2,6p "$0"; exit 2 ;;
esac
