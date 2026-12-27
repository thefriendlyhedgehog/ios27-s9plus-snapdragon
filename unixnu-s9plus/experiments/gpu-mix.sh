# The GPU recovery with work landing on display power changes (HANDOFF "GPU recovery"; card entry xnu-sleep: a Home press every
# 150 s, 8 times; iOS's Auto-Lock at 2 minutes).
#   SHELL_SCRIPT=experiments/gpu-mix.sh USB=1 ENTRY=xnu-sleep ./timed-run.sh <name>
# Follows the Mac's copy of the syslog. When a Home press arrives (SpringBoard "Received menu button") or the display turns off
# (BacklightServices "transitionToDisplayState:off"), SpringBoard is killed a second later, so launchd restarts it and backboardd
# redraws everything just as the display changes power (batt2: a Home press, then the recovery 1 s later; pair2: 8 s after the
# display went off). Ends 30 s after a lost device or a recovery, or after 22 minutes. Kills SpringBoard only (RW=1 for that).
RW=1
SYSLOG=$BASE.syslog.raw   # unmasked while the run goes: only matching lines are noted, IPs and MACs dropped
LOST='VK_ERROR_DEVICE_LOST|GpuRecoveryVictim|MadeBeforeRecovery|device lost'
done_lines=$(wc -l < "$SYSLOG" 2>/dev/null || echo 0)
kills=0 seen=
for i in $(seq 1 264); do
  pause 5
  total=$(wc -l < "$SYSLOG" 2>/dev/null || echo 0)
  new=$(tail -n +"$((done_lines + 1))" "$SYSLOG" 2>/dev/null | head -n "$((total - done_lines))")
  done_lines=$total
  if printf '%s\n' "$new" | grep -aqE "$LOST"; then seen=1; break; fi
  why=
  printf '%s\n' "$new" | grep -aq 'Received menu button' && why=home
  printf '%s\n' "$new" | grep -aq 'transitionToDisplayState:off' && why=${why:+$why-}display-off
  if [ -n "$why" ] && [ "$kills" -lt 16 ]; then
    pause 1
    kills=$((kills + 1))
    step "respring-$kills-$why" 'P=$(ps axo pid,comm | grep -E "/SpringBoard$" | grep -v grep | head -1 | (read p c; echo $p)); [ -n "$P" ] && kill -9 $P && echo "killed SpringBoard"; true'
  fi
done
note "${seen:+recovery seen}${seen:-no recovery} after $((i * 5)) s, $kills SpringBoard restarts"
[ -n "$seen" ] && pause 30
grep -aE "$LOST|TU: .*(failed|lost|hung|faulted)" "$SYSLOG" 2>/dev/null |
  grep -avE "[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+|([0-9a-fA-F]{2}:){5}|[0-9a-fA-F]{24,}" | head -8 | cut -c1-300 |
  while IFS= read -r l; do note "syslog: $l"; done
step procs 'ps axo pid,etime,comm | grep -E "backboardd|SpringBoard" | grep -v grep'
