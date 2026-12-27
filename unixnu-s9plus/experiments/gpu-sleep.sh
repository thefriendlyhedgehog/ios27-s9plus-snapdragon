# The GPU recovery after a display sleep (HANDOFF "GPU recovery"; card entry xnu-sleep: a Home press every 150 s, 8 times).
#   SHELL_SCRIPT=experiments/gpu-sleep.sh USB=1 ENTRY=xnu-sleep ./timed-run.sh <name>
# Watches the Mac's copy of the syslog (<name>.syslog.txt, from pair-watch.sh) for Turnip's lost device (its log goes to syslog
# since patches/mesa/mesa-log-syslog-on-apple.patch) and metal2vulkan's recovery, records the display power changes around it,
# and ends the run 30 s after the first one, or after 22 minutes with none. Read-only on the phone.
SYSLOG=$BASE.syslog.raw   # unmasked while the run goes (pair-watch.sh masks it into .syslog.txt at the end): only matching lines are noted, IPs and MACs dropped
seen=
for i in $(seq 1 132); do
  if grep -aqE "VK_ERROR_DEVICE_LOST|GpuRecoveryVictim|MadeBeforeRecovery|device lost" "$SYSLOG" 2>/dev/null; then seen=1; break; fi
  pause 10
done
if [ -n "$seen" ]; then
  note "recovery seen after $(( i * 10 )) s of watching"
  pause 30
else
  note "no recovery in 22 minutes"
fi
note "lost-device lines: $(grep -acE 'VK_ERROR_DEVICE_LOST|device lost' "$SYSLOG" 2>/dev/null)"
grep -aE "VK_ERROR_DEVICE_LOST|device lost|failed: 0x|GpuHang|GpuRecoveryVictim" "$SYSLOG" 2>/dev/null |
  grep -avE "[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+|([0-9a-fA-F]{2}:){5}|[0-9a-fA-F]{24,}" | head -5 | cut -c1-300 | while IFS= read -r l; do note "syslog: $l"; done
step procs 'ps axo pid,etime,comm | grep -E "backboardd|SpringBoard" | grep -v grep'
