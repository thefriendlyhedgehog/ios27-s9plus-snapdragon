#!/bin/sh
# Several apps at once, on the phone: opens each app, scrolls it, goes home, and comes back to it. Hands off; prints the start
# and end time. hangs.sh (on the Mac) then counts the freezes iOS itself recorded in that time.
#   ./dev-ssh.sh 'sh -s 2' < experiments/multitask/multitask.sh        2 rounds (the default)
P=/private/var/s9dev/bin
ROUNDS=${1:-2}
APPS="com.apple.Preferences com.apple.mobilesafari com.apple.mobilecal com.apple.mobilenotes com.apple.mobileslideshow com.apple.mobiletimer com.apple.AppStore com.apple.reminders"
date "+start %Y-%m-%d %H:%M:%S"
r=0
while [ $r -lt "$ROUNDS" ]; do
  for a in $APPS; do
    $P/s9open $a >/dev/null 2>&1 || echo "no $a"
    sleep 3
    $P/s9hid swipe 0.5 0.75 0.5 0.30 >/dev/null 2>&1
    sleep 1
    $P/s9hid swipe 0.5 0.35 0.5 0.80 >/dev/null 2>&1
    sleep 1
  done
  $P/s9hid menu >/dev/null 2>&1
  sleep 2
  r=$((r + 1))
done
date "+end %Y-%m-%d %H:%M:%S"
