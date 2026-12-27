#!/bin/bash
# lab.sh RUN SECS "label" "cmd;cmd" : what the phone draws from its battery (mA) over SECS, after some debug.s9lab commands or s9dark=N.
#   ./dev-ssh.sh '/private/var/s9dev/bin/s9sysctl -w debug.s9chg=3'       first: runs on the battery with the cable in (2: charges again)
#   experiments/power/lab.sh uw56 80 "storage awake" "w 1d84018 0"        entry xnu-ios27-lab; RUN is timed-run.sh's name
#   experiments/power/lab.sh uw56 80 "no savings" "s9dark=0"              S9Dark.h's mask, any entry
# Wait ten minutes after a boot, look at the median, and do each setting twice: iOS's own background work comes and goes.
cd "$(dirname "$0")/../.." || exit 1; F=out/logs/$1.klog.txt; SC=/private/var/s9dev/bin/s9sysctl; C=""
IFS=';' read -ra A <<< "$4"; for x in "${A[@]}"; do case "$x" in s9dark=*) C="$C $SC -w debug.$x >/dev/null;";; "") ;; *) C="$C $SC -w 'debug.s9lab=$x' >/dev/null;";; esac; done
a=$(($(wc -c < $F)+1)); [ -n "$C" ] && ./dev-ssh.sh "$C" 2>&1 | tail -2; sleep 12; tail -c +$a $F | LC_ALL=C grep -a "s9lab:" | cut -c1-150
b=$(($(wc -c < $F)+1)); sleep $2
tail -c +$b $F | LC_ALL=C python3 -c "
import sys,re
t=sys.stdin.buffer.read().decode('latin1'); x=sorted(-int(m) for m in re.findall(r's9batt: \d+ s: .*? mV, (-?\d+) mA .*cnfg0 10',t)); c=[int(m) for m in re.findall(r's9cputop: \d+ s: all (\d+)%',t)]
n=len(x); lo=x[:max(1,n//2)]
print('%-28s median %4d  low half %4d  mean %4d  n %d cpu %.0f%%'%('$3',x[n//2],sum(lo)/len(lo),sum(x)/n,n,sum(c)/max(1,len(c))) if n else 'no readings')"
