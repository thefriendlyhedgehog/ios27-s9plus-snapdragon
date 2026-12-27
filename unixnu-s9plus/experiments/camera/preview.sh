#!/bin/zsh
# campreview.sh RUN LETTER [APP]: open a camera app for 26 s; the pictures s9cam sent, the preview's rate and delay, the GPU's submissions
# Needs a running xnu-ios27-cam entry (dev-ssh.sh) and its log, out/logs/RUN.klog.txt. Numbers only: it saves no picture.
cd ${0:A:h}/../..
A=${3:-com.apple.camera}; F=out/logs/$1$2.cam.txt
./dev-ssh.sh "PATH=/private/var/s9dev/bin:\$PATH; s9log -t 34 -P 'process == \"s9cam\" OR (process == \"cameracaptured\" AND subsystem == \"com.apple.cameracapture\")' 2>/dev/null & sleep 2; PATH=/private/var/s9dev/bin:\$PATH; s9open $A; sleep 26; s9open com.apple.calculator; wait" > $F
grep -aE 's9cam: ' $F | cut -c1-140; grep -a 'intermediate pass\|avg. latency\|Summary\|-21774' $F | sed -E 's/.*<0x[0-9a-f]+\[//' | cut -c1-200 | head -20
sleep 8; grep -aE 's9gpu: submits ' out/logs/$1.klog.txt | tail -4 | cut -c1-300
