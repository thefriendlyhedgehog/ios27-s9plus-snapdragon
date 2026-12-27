#!/bin/bash
# stacks.sh PROCESS RUN OUT.json : every thread's stack of a running iOS process, through debugserver on the phone and no lldb (lldb reads
# the shared cache over the link and never finishes). RUN is the running test's name: the pid comes from its exec log. The process is
# stopped for a few seconds, then let go. Then: names.py OUT.json for image and unslid address of each frame.
set -euo pipefail
cd "$(dirname "$0")/../.."
P=$(LC_ALL=C grep -aE "exec: pid [0-9]+ $1," "out/logs/$2.klog.txt" | tail -1 | sed -E 's/.*pid ([0-9]+) .*/\1/'); echo "pid $P"
./dev-ssh.sh true   # makes the USB forward
K=out/devroot-24B156/ssh/id_ed25519; [ -f "$K" ] || K=out/devroot/ssh/id_ed25519
ssh -q -i "$K" -p "${PORT:-2222}" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes \
	-L 12345:127.0.0.1:12345 root@127.0.0.1 "/private/var/s9dev/bin/debugserver 127.0.0.1:12345 --attach=$P" >/dev/null 2>&1 & T=$!
trap 'kill $T 2>/dev/null || true' EXIT
sleep 4; python3 experiments/stacks/stacks.py "$3"
