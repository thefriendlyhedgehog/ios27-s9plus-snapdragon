# The Wi-Fi probe (Sdm845Wifi.cpp; docs/wifi.md, HANDOFF "Wi-Fi"). Read-only on iOS's side.
#   SHELL_SCRIPT=experiments/wifi.sh USB=1 ENTRY=xnu-dev ./timed-run.sh <name>
# The kernel logs "s9wifi:" lines (PCIe0, the BCM4361) into <name>.xnu.txt a few seconds after the UFS driver starts; this only
# checks that the boot went on normally afterwards, then lets the run end.
step procs 'ps axo pid,etime,comm | grep -cE "."'
step ifaces 'ifconfig -l 2>/dev/null || ls /dev | grep -c bpf'
pause 30
step procs-later 'ps axo pid,etime,comm | grep -E "SpringBoard|wifid|configd" | grep -v grep'
