#!/bin/bash
# torn.sh: torn.py's three cases against the running iOS (the kernel must have s9-objc-torn-hit.patch). Writes nothing on the phone.
set -euo pipefail
cd "$(dirname "$0")/../.."
K=out/devroot-24B156/ssh/id_ed25519; [ -f "$K" ] || K=out/devroot/ssh/id_ed25519
B=/private/var/s9dev/bin
count() { ./dev-ssh.sh "$B/s9sysctl kern.s9_pac.objc_torn kern.s9_pac.objc_torn_lost" | tr "\n" " " || true; echo; }
count
for M in ${*:-hit mismatch empty}; do
	echo "-- $M"
	ssh -q -i "$K" -p "${PORT:-2222}" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes -L 12345:127.0.0.1:12345 \
		root@127.0.0.1 "$B/debugserver 127.0.0.1:12345 -- $B/s9sysctl kern.ostype" > /dev/null 2>&1 & T=$!
	sleep 5; python3 experiments/objc-torn/torn.py "$M" || true
	sleep 1; kill $T 2>/dev/null || true; wait $T 2>/dev/null || true
done
count
