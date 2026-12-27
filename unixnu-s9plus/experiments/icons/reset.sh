#!/bin/bash
# Reset iOS's icon cache on #30 and look at Settings in the next boot (approved 2026-12-19). The kernel renames the cache folder
# (Sdm845UfsProbe.cpp, "iconreset"), iOS builds a fresh one after the reboot. Run it beside a timed-run.sh with KEEP=1:
#   PAIR=0 ENTRY=xnu-ios27-user KEEP=1 CLEAN=0 CODE_RANGES=... USB=1 ./timed-run.sh NAME &   then   experiments/icons/reset.sh NAME
# It ends the run itself, whatever happens, so the phone goes back to Lineage.
set -uo pipefail
S=$(cd "$(dirname "$0")/../.." && pwd); cd "$S"; NAME=${1:?name}; B=out/logs/$NAME; ENTRY=${ENTRY:-xnu-ios27-user}
P=/private/var/s9dev/bin
say() { echo "$(date +%T) $*"; }
trap 'say "ending the run"; WAIT=60 ./dev-ssh.sh --end' EXIT
WAIT=900 ./dev-ssh.sh true || { say "no shell"; exit 1; }
say "shell up"
OLD=$(./dev-ssh.sh "$P/s9sysctl -n debug.s9boot")
[ -n "$OLD" ] || { say "no boot token"; exit 1; }
./dev-ssh.sh "echo 'iconreset $OLD' > /private/var/s9dev/run/mgreset" || exit 1
for i in $(seq 1 30); do grep -aq "s9mgreset:" "$B.klog.txt" 2>/dev/null && break; sleep 2; done
grep -a "s9mgreset:" "$B.klog.txt"
grep -qa "s9mgreset:.* moved aside to " "$B.klog.txt" || { say "the cache was NOT moved aside; stopping"; exit 1; }
sleep 4
./dev-ssh.sh --reboot "$ENTRY" || exit 1
# the next boot: a shell whose boot token differs
T=
for i in $(seq 1 180); do
  T=$(./dev-ssh.sh "$P/s9sysctl -n debug.s9boot" 2>/dev/null); [ -n "$T" ] && [ "$T" != "$OLD" ] && break; T=; sleep 4
done
[ -n "$T" ] || { say "no second boot"; exit 1; }
say "second boot's shell up"
# SpringBoard refuses opens early in a boot: ask until Settings opens
opened=0
for i in $(seq 1 40); do
  out=$(./dev-ssh.sh "$P/s9hid menu; sleep 2; $P/s9open com.apple.Preferences" 2>&1)
  case $out in *"Preferences opened"*) opened=1; break;; esac; sleep 5
done
say "Settings: $(echo "$out" | tail -1)"
[ $opened = 1 ] || exit 1
# a shot every ~15 s until two in a row are equal (at least 60 s in, at most 5 minutes)
t0=$(date +%s); last=
for i in $(seq 1 20); do
  sleep 15; ./fb-shot.sh "$B-settings-$i.png" 2>&1 | tail -1
  h=$(shasum "$B-settings-$i.png" | cut -d' ' -f1); e=$(( $(date +%s) - t0 ))
  [ "$h" = "$last" ] && [ $e -ge 60 ] && { say "settled after $e s, shot $i"; break; }
  [ $e -ge 300 ] && { say "not settled after $e s"; break; }
  last=$h
done
# the lower half of the sidebar, then the home screen; each shot repeats until two in a row are equal (at most 8)
settle() {
  local h last= i
  for i in 1 2 3 4 5 6 7 8; do
    ./fb-shot.sh "$B-$1.png" 2>&1 | tail -1; h=$(shasum "$B-$1.png" | cut -d' ' -f1); [ "$h" = "$last" ] && break; last=$h; sleep 5
  done
}
./dev-ssh.sh "$P/s9hid swipe 0.18 0.85 0.18 0.15; sleep 1; $P/s9hid swipe 0.18 0.85 0.18 0.15"; settle lower
./dev-ssh.sh "$P/s9hid menu"; settle home
