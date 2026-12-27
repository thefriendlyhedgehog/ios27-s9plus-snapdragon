# The CPU governor under a known load (HANDOFF "Thermals"): idle, one busy thread for 30 s, idle, two for 30 s, idle. The kernel's
# "s9therm:" lines (<name>.xnu.txt, every 10 s) show each cluster's average MHz and busiest share; the steps give the times.
#   SHELL_SCRIPT=experiments/therm-load.sh USB=1 ENTRY=xnu-dev ./timed-run.sh <name>
# Modest on purpose: at most two cores busy, 30 s at a time, with the thermal limit on.
pause 120
note "idle before the load"
pause 30
step busy1 'timeout 30 bash -c "while :; do :; done"; echo done'
pause 40
step busy2 'timeout 30 bash -c "while :; do :; done" & timeout 30 bash -c "while :; do :; done"; wait; echo done'
pause 60
note "idle after the load"
step procs 'ps -A -o pid=,%cpu=,comm= | sort -k2 -rn | head -15'
