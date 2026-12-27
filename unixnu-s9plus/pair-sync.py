#!/usr/bin/env python3
# Keeps the Mac's pair records for the S9+'s iOS in step (HANDOFF "USB to the Mac", "Pairing: the UDID"), through usbmuxd's socket.
#
#   python3 -I unixnu-s9plus/pair-sync.py          before anything talks to lockdownd, at every attach (pair-watch.sh does it)
#   python3 -I unixnu-s9plus/pair-sync.py adopt    after a fresh pairing: makes that record the canonical one
#
# Why: iOS here has no ECID or serial for MobileGestalt, so lockdownd's UniqueDeviceID (and the USB serial) is forty f's. Apple's
# usbmuxd files the Mac's record under that UDID. libusbmuxd (2.1, sanitize_udid) replaces the last 8 digits of an all-f UDID with
# usbmuxd's device number, which is new at every attach, so libimobiledevice reads and saves a record under a new name each boot
# and never finds the last boot's pairing. Meanwhile Apple's usbmuxd finds its own stale record under the all-f name, fails to
# start a session (InvalidHostID), pairs again by itself, gets PasswordProtected (the lock screen is up), and the Trust prompt that
# raised is cancelled 0.8 s later; lockdownd then refuses every pair request on that connection until the device leaves the bus.
#
# The phone keeps its side (/private/var/root/Library/Lockdown/pair_records/<HostID>.plist on #32) across boots. So one record is
# canonical: the one under the all-f name, which Apple's usbmuxd uses. Default mode copies it to the name libusbmuxd uses for every
# device listed now. "adopt" copies the record libusbmuxd's name holds (from a pairing just made) to the all-f name, and to every
# other listed device's name. Prints hashes of HostIDs only; never the UDID, keys or certificates.
import hashlib
import plistlib
import socket
import struct
import sys

ALLF = 'f' * 40


def h(s):
    return 'h#' + hashlib.sha1(str(s).upper().encode()).hexdigest()[:6]


def mux(msg):
    s = socket.socket(socket.AF_UNIX)
    s.settimeout(10)
    s.connect('/var/run/usbmuxd')
    msg.update(ClientVersionString='pair-sync', ProgName='pair-sync')
    body = plistlib.dumps(msg)
    s.sendall(struct.pack('<IIII', 16 + len(body), 1, 8, 1) + body)
    head = b''
    while len(head) < 16:
        head += s.recv(16 - len(head))
    n = struct.unpack('<I', head[:4])[0] - 16
    data = b''
    while len(data) < n:
        data += s.recv(n - len(data))
    s.close()
    return plistlib.loads(data)


def read(key):
    r = mux({'MessageType': 'ReadPairRecord', 'PairRecordID': key})
    return r.get('PairRecordData')


def save(key, data, dev):
    r = mux({'MessageType': 'SavePairRecord', 'PairRecordID': key, 'PairRecordData': data, 'DeviceID': dev})
    return r.get('Number', -1) == 0


def host(data):
    return h(plistlib.loads(data).get('HostID')) if data else 'none'


def main():
    adopt = sys.argv[1:] == ['adopt']
    devs = [(d['DeviceID'], d['Properties'].get('SerialNumber', '')) for d in mux({'MessageType': 'ListDevices'}).get('DeviceList', [])]
    devs = [(i, u) for i, u in devs if u.lower() == ALLF]
    if not devs:
        print('pair-sync: no all-f device listed')
        return 1
    names = [(i, ALLF[:32] + '%08x' % i) for i, _ in devs]
    canon = read(ALLF)
    if adopt:
        fresh = next((read(n) for _, n in names if read(n)), None)
        if not fresh:
            print('pair-sync: nothing to adopt')
            return 1
        canon = fresh
        save(ALLF, canon, devs[0][0])
        print(f'pair-sync: adopted {host(canon)} as the canonical record')
    if not canon:
        print('pair-sync: no canonical record yet (pair once, then "adopt")')
        return 2
    rc = 0
    for i, n in names:
        if read(n) == canon:
            print(f'pair-sync: device {i} already has {host(canon)}')
        elif save(n, canon, i):
            print(f'pair-sync: device {i} now has {host(canon)}')
        else:
            print(f'pair-sync: device {i}: save failed')
            rc = 1
    return rc


if __name__ == '__main__':
    sys.exit(main())
