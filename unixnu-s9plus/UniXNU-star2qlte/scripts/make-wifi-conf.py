#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Makes the Wi-Fi config Sdm845Wifi.cpp joins with (s9wifi=6): run it yourself, in your own terminal.
#   python3 -I UniXNU-star2qlte/scripts/make-wifi-conf.py out/wifi/secret/wifi.conf
# It asks for the network's name and its WPA2 passphrase (not echoed), derives the PMK as WPA2-PSK does (PBKDF2-HMAC-SHA1, the SSID
# as salt, 4096 rounds, 32 bytes), and writes two lines, "ssid=<hex>" and "pmk=<hex>", to the file with mode 600. The passphrase
# itself is never written. Nothing about the network is printed. out/ is git-ignored; put the file on #32 with
#   ./data-put.sh out/wifi/secret/wifi.conf s9dev/etc/wifi.conf 0600
# then remove the local copy (rm -P out/wifi/secret/wifi.conf). The PMK is as good as the passphrase for this network: treat the file
# (and data-put.sh's copies of #32 under out/data-copy/) as secret.
import getpass
import hashlib
import os
import pathlib
import sys

out = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else 'out/wifi/secret/wifi.conf')
ssid = input('Network name (SSID): ').encode('utf-8')
if not 1 <= len(ssid) <= 32:
    sys.exit('the network name must be 1 to 32 bytes')
passphrase = getpass.getpass('WPA2 passphrase (not shown): ').encode('utf-8')
if not 8 <= len(passphrase) <= 63:
    sys.exit('a WPA2 passphrase is 8 to 63 characters')
if getpass.getpass('Again: ').encode('utf-8') != passphrase:
    sys.exit('the two entries differ')
pmk = hashlib.pbkdf2_hmac('sha1', passphrase, ssid, 4096, 32)
del passphrase
out.parent.mkdir(parents=True, exist_ok=True)
os.chmod(out.parent, 0o700)
fd = os.open(out, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
with os.fdopen(fd, 'w') as f:
    f.write(f'ssid={ssid.hex()}\npmk={pmk.hex()}\n')
os.chmod(out, 0o600)
print(f'written: {out} (mode 600)')
