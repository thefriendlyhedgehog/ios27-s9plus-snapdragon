# The boot timeline's shell side (HANDOFF "Boot speed", docs/ios26-27.md "Boot speed on 24B156"):
#   STAMP=1 SHELL_SCRIPT=$PWD/boot-probe.sh USB=1 ./timed-run.sh <name>; python3 -I boot-timeline.py <name>
# Read-only. Every process's start time on the phone's clock, once as the shell answers and again 60 s later. The "phone epoch"
# line, which STAMP=1 stamps with the Mac's clock as it arrives, puts the phone's clock on the Mac's, and pid 0's start
# (kernel_task) is XNU's boot time, the phone's reset as XNU's uptime counts it.
export PATH=/private/var/s9dev/bin:/private/var/s9dev/sbin:$PATH
echo "== phone epoch $(date +%s.%N) local $(date '+%F %T')"
for round in 1 2; do
	echo "== round $round: $(date '+%F %T.%N')"
	echo "== processes: $(ps ax | wc -l)"
	# lstart has whole seconds; etime counts from it
	ps -axo pid=,lstart=,etime=,time=,comm= | sort -n
	[ $round = 1 ] && sleep 60
done
echo "== phone epoch $(date +%s.%N) local $(date '+%F %T')"
