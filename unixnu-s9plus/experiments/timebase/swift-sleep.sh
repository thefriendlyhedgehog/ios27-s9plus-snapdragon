#!/bin/bash
# swift-sleep.sh: swift-sleep.py against the running iOS. Writes nothing on the phone.
set -euo pipefail
cd "$(dirname "$0")/../.."
K=out/devroot-24B156/ssh/id_ed25519; [ -f "$K" ] || K=out/devroot/ssh/id_ed25519
B=/private/var/s9dev/bin
ssh -q -i "$K" -p "${PORT:-2222}" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes -L 12345:127.0.0.1:12345 \
	root@127.0.0.1 "$B/debugserver 127.0.0.1:12345 -- $B/s9sysctl kern.ostype" > /dev/null 2>&1 & T=$!
trap 'kill $T 2>/dev/null || true' EXIT
sleep 5; python3 experiments/timebase/swift-sleep.py
