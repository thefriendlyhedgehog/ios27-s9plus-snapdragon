#!/bin/bash
# ab.sh OUT SCRIPT MODE... : run SCRIPT (settings or multitask) on the phone once per mode of a sysctl, in one boot, and append "script mode|start|end"
# to OUT; hangs.sh then counts the freezes of each round. Boots and warm-up differ more than most fixes do (the same build gave 18.3 s, then 10 s), so
# compare within a boot, after one round that doesn't count, and alternate the modes:
#   experiments/multitask/ab.sh out/logs/x-ab.txt settings 0 3 3 0 0 3
#   VAR=debug.s9uibig DEF=1 LOAD=8 ROUNDS=1 GAP=30 experiments/multitask/ab.sh out/logs/y-ab.txt settings 0 1 1 0 0 1
# VAR, DEF  the sysctl and the value put back at the end (debug.s9mem and 3: Sdm845Thermal.cpp; 1 the L3 and 2 DDR follow the big cluster, 4 both
#           clusters held at their cap). debug.s9uibig (s9-ui-big-first.patch): 1 the screen's threads take a busy big core, 0 they don't.
# LOAD      that many shell loops run beside each round (0), as a phone busy with other work; they end with the round
# ROUNDS    the script's own rounds (2); GAP  seconds to rest before each round (0), for the heat
cd "$(dirname "$0")/../.." || exit 1
OUT=$1; T=$2; shift 2
VAR=${VAR:-debug.s9mem}; DEF=${DEF:-3}; LOAD=${LOAD:-0}
set_mode() { ./dev-ssh.sh "/private/var/s9dev/bin/s9sysctl -w '$VAR=$1'" > /dev/null || echo "mode $1 not set" >&2; }
script() {
  echo "PIDS=; n=0; while [ \$n -lt $LOAD ]; do (while :; do :; done) >/dev/null 2>&1 & PIDS=\"\$PIDS \$!\"; n=\$((n + 1)); done"
  echo 'trap "kill $PIDS 2>/dev/null" EXIT HUP TERM INT'
  cat "experiments/multitask/$T.sh"
}
for m in "$@"; do
  sleep "${GAP:-0}"
  set_mode "$m"
  R=$(script | ./dev-ssh.sh "sh -s ${ROUNDS:-2}")
  echo "$T $m|$(echo "$R" | awk '/^start/{print $2" "$3}')|$(echo "$R" | awk '/^end/{print $2" "$3}')" >> "$OUT"
done
set_mode "$DEF"
echo done >> "$OUT"
