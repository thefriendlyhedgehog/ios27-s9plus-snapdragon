# A system snapshot of the running iOS (dev-script.sh; HANDOFF "The debug loop over USB", "Experiments"). Read-only.
#   SHELL_SCRIPT=experiments/snapshot.sh USB=1 ENTRY=xnu-dev ./timed-run.sh <name>
# Two samples of the processes and memory, 120 s apart, plus everything else once. iOS ships no sysctl or uptime binary, and
# ps's RSS column reads 0 (ps lacks the task-port entitlement), so memory comes from vm_stat, footprint and zprint.
# A system tool with a launch constraint on its parent (ioreg) is killed silently; check <name>.xnu.txt for "Launch Constraint".
step uptime 'date; uname -a; echo "launchd started: $(ps -o lstart= -p 1), up $(ps -o etime= -p 1)"; nproc'
step processes 'echo "processes: $(ps ax | wc -l)"; ps axo pid,ppid,user,stat,%cpu,etime,time,comm | sort -n'
step memory 'vm_stat; echo "== zprint, largest zones"; zprint 2>&1 | sort -k5 -rn 2>/dev/null | head -n 15'
step footprint 'footprint -a 2>&1 | grep -v -E "^ +0 B " | head -n 60'
step mounts 'mount; df -k'
# No ioreg: AMFI kills /usr/sbin/ioreg when our bash starts it (Launch Constraint Violation, SIGKILL; exp2, exp3), so it prints
# nothing and leaves a crash report each time. No thermal source works from the shell yet.
step tools 'for d in /bin /sbin /usr/bin /usr/sbin; do echo "== $d: $(ls "$d" | wc -l)"; ls "$d" | tr "\n" " "; echo; done'
step s9devd 'tail -n 20 /private/var/s9dev/log/s9devd.log'
pull s9dev-log /private/var/s9dev/log
pause 120
step processes-later 'echo "processes: $(ps ax | wc -l)"; ps axo pid,ppid,user,stat,%cpu,etime,time,comm | sort -n'
step memory-later 'vm_stat'
# step's exit status (and $STEP_OUT) let a later step depend on an earlier one
if step springboard 'ps axo pid=,etime=,comm= | grep -E "SpringBoard|backboardd" | grep -v grep'; then
	note "SpringBoard and backboardd are up"
else
	step springboard-crashes 'ls -lt /var/mobile/Library/Logs/CrashReporter | head -n 20'
fi
