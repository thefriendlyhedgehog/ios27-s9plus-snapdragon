#!/bin/bash
# A long boot of the everyday entry (xnu-ios27-user, no s9wdog limit), watched hands-off: every STEP s the uptime, the UI's
# processes and #30's free space, an app opened now and then, and a screenshot at the end. Run beside a boot (run.sh does it):
#   experiments/user/long.sh <run name>       (log in out/logs/<name>.long.txt, shots in out/logs/<name>-long-*.png)
# LONG= seconds of uptime to reach before it stops (default 2700, well past the old 1500 s limit).
# QUIET=1: no Home presses, no apps opened, no screenshots (a sleep test: sleep7's "self-wakes" were this script's s9hid menu).
set -uo pipefail
S=$(cd "$(dirname "$0")/../.." && pwd); NAME=${1:?name}; L=$S/out/logs; OUT=$L/$NAME.long.txt; B=/private/var/s9dev/bin
LONG=${LONG:-2700}; STEP=${STEP:-300}
cd "$S"
sh_() { ./dev-ssh.sh "$@" 2>&1; }
until ./dev-ssh.sh true >/dev/null 2>&1; do sleep 10; done
echo "$(date +%T) dev shell up" | tee "$OUT"
# PRE= a command for the dev shell once it is up (e.g. restarting backboardd while the syslog capture runs), WAIT_PRE= s before it
if [ -n "${PRE:-}" ]; then sleep "${WAIT_PRE:-30}"; echo "$(date +%T) pre: $PRE" | tee -a "$OUT"; sh_ "$PRE" | tail -3 | tee -a "$OUT"; sleep 30; fi
APPS=(${APPS_FIRST:-} com.apple.Preferences com.apple.mobilenotes com.apple.mobilesafari com.apple.Maps com.apple.mobilecal com.apple.mobiletimer)
i=0
while :; do
  up=$(sh_ "$B/s9sysctl kern.boottime" | sed -nE 's/.*{ sec = ([0-9]+).*/\1/p')   # the shell has no sysctl(8)
  now=$(sh_ 'date +%s' | tr -dc 0-9)
  [ -n "$up" ] && [ -n "$now" ] && secs=$((now - up)) || secs=-1
  procs=$(sh_ 'ps axo pid,comm' | grep -E 'backboardd|SpringBoard' | awk '{n=$2; sub(".*/","",n); printf "%s %s, ", n, $1}')
  free=$(sh_ 'df -m /private/var' | awk 'NR==2{print $4" MB free"}')
  apps=$(sh_ "$B/s9open -l" | grep -c '^[a-z]')
  echo "$(date +%T) up ${secs} s; ${procs}${free}, ${apps} apps" | tee -a "$OUT"
  [ "$secs" -ge "$LONG" ] && break
  if [ "${QUIET:-0}" != 1 ]; then
    app=${APPS[$((i % ${#APPS[@]}))]}; i=$((i + 1))
    sh_ "$B/s9hid menu; sleep 2; $B/s9open $app" | tail -1 | tee -a "$OUT"
    sleep 10
    ./fb-shot.sh "$L/$NAME-long-$i.png" 2>&1 | tail -1 | tee -a "$OUT"
    sh_ "$B/s9hid menu" >/dev/null
  fi
  sleep "$STEP"
done
if [ "${QUIET:-0}" != 1 ]; then
  sh_ "$B/s9hid menu" >/dev/null; sleep 5
  ./fb-shot.sh "$L/$NAME-long-end.png" 2>&1 | tail -1 | tee -a "$OUT"
fi
echo "$(date +%T) done" | tee -a "$OUT"
