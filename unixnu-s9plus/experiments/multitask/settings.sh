#!/bin/sh
# Settings only, on the phone: opens it, goes through its pages and scrolls each. Changes no setting. hangs.sh then counts the freezes.
#   ./dev-ssh.sh 'sh -s 2' < experiments/multitask/settings.sh        2 rounds (the default)
P=/private/var/s9dev/bin
ROUNDS=${1:-2}
date "+start %Y-%m-%d %H:%M:%S"
r=0
while [ $r -lt "$ROUNDS" ]; do
  $P/s9hid menu >/dev/null 2>&1; sleep 2
  for page in "" Bluetooth ACCESSIBILITY General DISPLAY BATTERY_USAGE Sounds NOTIFICATIONS_ID; do
    date "+page ${page:-top} %H:%M:%S"
    if [ -z "$page" ]; then $P/s9open com.apple.Preferences >/dev/null 2>&1; else $P/s9open -u "prefs:root=$page" >/dev/null 2>&1; fi
    sleep 4
    $P/s9hid swipe 0.5 0.75 0.5 0.35 >/dev/null 2>&1; sleep 1
    $P/s9hid swipe 0.5 0.35 0.5 0.75 >/dev/null 2>&1; sleep 1
  done
  r=$((r + 1))
done
$P/s9hid menu >/dev/null 2>&1
date "+end %Y-%m-%d %H:%M:%S"
