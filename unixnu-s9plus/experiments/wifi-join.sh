# Wi-Fi association, DHCP and the shell over Wi-Fi (Sdm845Wifi.cpp s9wifi=6; docs/wifi.md, HANDOFF "Wi-Fi").
#   SHELL_SCRIPT=experiments/wifi-join.sh USB=1 ENTRY=xnu-dev ./timed-run.sh <name>
# Needs /private/var/s9dev/etc/wifi.conf on #32 (UniXNU-star2qlte/scripts/make-wifi-conf.py, run by the user). The kernel logs the join
# as states ("s9wifi: join: ..."); this waits for the lease (the kernel writes its address to /private/var/s9dev/run/wifi.addr, since
# iOS has no ifconfig in the shell's PATH and the devroot no awk), starts a second dropbear on that address (keys only, as the USB
# one), and logs in over Wi-Fi from the Mac. The address stays in variables and that file: nothing here prints it.
for i in $(seq 1 36); do
  step lease 'test -s /private/var/s9dev/run/wifi.addr && echo "lease: yes"' > /dev/null && break
  pause 5
done
step lease-final 'test -s /private/var/s9dev/run/wifi.addr && echo "lease: yes" || echo "lease: no"; true'
step dropbear-wifi <<'X'
# s9devd starts it within 5 s of the lease (wifi_watch); start one by hand only on an older devroot
for i in 1 2 3 4; do [ -s /private/var/s9dev/run/dropbear-wifi.pid ] && break; sleep 2; done
if [ ! -s /private/var/s9dev/run/dropbear-wifi.pid ]; then
  A=$(head -n 1 /private/var/s9dev/run/wifi.addr 2>/dev/null)
  [ -n "$A" ] || { echo "no address"; exit 1; }
  /private/var/s9dev/sbin/dropbear -E -s -p "$A:22" -r /private/var/s9dev/etc/dropbear_ed25519_host_key -D /private/var/s9dev/etc \
    -P /private/var/s9dev/run/dropbear-wifi.pid < /dev/null > /dev/null 2>&1
  echo "started by hand"
fi
sleep 1
ps axo comm | grep -c "[d]ropbear"
X
# The Mac's side: the address into a variable only, then a login over Wi-Fi (the USB link is usbmux, not IP, so this can't go over it)
K=$S/out/devroot-24B156/ssh/id_ed25519; [ -f "$K" ] || K=$S/out/devroot/ssh/id_ed25519
WIFI_ADDR=$("$S/dev-ssh.sh" 'head -n 1 /private/var/s9dev/run/wifi.addr' 2>/dev/null | tr -d '\r\n ')
if [ -n "$WIFI_ADDR" ]; then
  T0=$(date +%s)
  R=$(ssh -q -i "$K" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR \
        -o ConnectTimeout=15 -o BatchMode=yes "root@$WIFI_ADDR" 'id -u; uname -s' 2>/dev/null)
  RC=$?
  note "ssh over Wi-Fi: exit $RC in $(( $(date +%s) - T0 )) s, answer: $(echo ${R:-none} | tr '\n' ' ')"
else
  note "ssh over Wi-Fi: no address from the lease"
fi
unset WIFI_ADDR R RC
# dev-ssh.sh over Wi-Fi itself: save the address (mode 600, not printed), then run a command with WIFI=1
"$S/dev-ssh.sh" --save-wifi > /dev/null 2>&1 && R=$(WIFI=1 "$S/dev-ssh.sh" 'id -u' 2>/dev/null) && note "WIFI=1 dev-ssh.sh: ok, uid ${R:-?}" || note "WIFI=1 dev-ssh.sh: failed"
unset R
step after 'ps axo comm | grep -c "[d]ropbear"; true'
