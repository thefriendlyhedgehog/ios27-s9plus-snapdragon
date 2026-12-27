#!/usr/bin/env python3
# Makes a lockdown pairing for the S9+'s iOS on the Mac, without the phone's Trust prompt (docs/ios26-27.md, "Plan: pairing
# without a tap"):
#
#   python3 -I unixnu-s9plus/make-pair-record.py DEVICE_KEY_PLIST OUT_DIR
#
# DEVICE_KEY_PLIST is pair-watch.sh's <name>.devicepublickey.plist (lockdownd's DevicePublicKey, read unpaired). OUT_DIR (made
# 0700) gets:
#   mac.plist    the Mac's half (the seven keys of an Apple usbmuxd record, with the root and host private keys), mode 0600;
#                pair-sync.py install saves it to usbmuxd under the all-f UDID
#   phone.plist  the phone's half, as lockdownd keeps it in /private/var/root/Library/Lockdown/pair_records/<HostID>.plist
#                (the eight keys of 21H461's record on #32), no private keys
#   report.json  hashes only
# The certificates are libimobiledevice's (pair_record_generate_keys_and_certs), as the Mac's 21H461 record has them: RSA 2048,
# serial 0, an empty subject and issuer, ten years (from 30 days back), sha256; the root CA:TRUE (critical), the host and device certificates
# CA:FALSE (critical) with digitalSignature and keyEncipherment (critical), and a subject key identifier on the device's only.
# SystemBUID is the Mac's (usbmuxd ReadBUID). Never prints a key, a certificate, the HostID or the BUID; only their hashes.
import hashlib
import json
import os
import plistlib
import subprocess
import sys
import tempfile
import time
import uuid
from pathlib import Path

here = Path(__file__).resolve().parent
exec(compile((here / 'pair-sync.py').read_text().split('def main')[0], 'pair-sync.py', 'exec'))  # mux(), h()

if len(sys.argv) != 3:
    sys.exit('usage: make-pair-record.py DEVICE_KEY_PLIST OUT_DIR')
key = plistlib.loads(Path(sys.argv[1]).read_bytes())
if not isinstance(key, bytes) or b'BEGIN RSA PUBLIC KEY' not in key:
    sys.exit('make-pair-record: not a DevicePublicKey (PEM RSA public key) plist')
out = Path(sys.argv[2])
out.mkdir(mode=0o700, parents=True, exist_ok=True)
os.chmod(out, 0o700)
if (out / 'mac.plist').exists():
    sys.exit(f'make-pair-record: {out}/mac.plist exists; use a new OUT_DIR')
buid = mux({'MessageType': 'ReadBUID'}).get('BUID')
if not buid:
    sys.exit('make-pair-record: usbmuxd gave no BUID')
host_id = str(uuid.uuid4()).upper()

EXT = {
    'root': 'basicConstraints = critical, CA:TRUE\nsubjectKeyIdentifier = none\nauthorityKeyIdentifier = none\n',
    'host': 'basicConstraints = critical, CA:FALSE\nkeyUsage = critical, digitalSignature, keyEncipherment\n'
            'subjectKeyIdentifier = none\nauthorityKeyIdentifier = none\n',
    'device': 'basicConstraints = critical, CA:FALSE\nkeyUsage = critical, digitalSignature, keyEncipherment\n'
              'subjectKeyIdentifier = hash\nauthorityKeyIdentifier = none\n',
}


def ssl(*a):
    subprocess.run(['openssl', *a], check=True, capture_output=True)


def der_items(b, at=0, end=None):
    """The (start, header length, content length) of each DER item from at to end."""
    end = len(b) if end is None else end
    while at < end:
        n, hl = b[at + 1], 2
        if n & 0x80:
            k = n & 0x7f
            n, hl = int.from_bytes(b[at + 2:at + 2 + k], 'big'), 2 + k
        yield at, hl, n
        at += hl + n


def signed_by(t, cert, ca_pub):
    """openssl verify can't check these: with an empty subject and issuer every certificate looks self-signed (error 18, as
    the Mac's 21H461 certificates do too). So the signature itself: sha256 over tbsCertificate with the root's key."""
    der = subprocess.run(['openssl', 'x509', '-in', cert, '-outform', 'DER'], check=True, capture_output=True).stdout
    (s, hl, n), = list(der_items(der))
    (ts, thl, tn), _alg, (gs, ghl, gn) = list(der_items(der, s + hl, s + hl + n))
    (t / 'tbs').write_bytes(der[ts:ts + thl + tn])
    (t / 'sig').write_bytes(der[gs + ghl + 1:gs + ghl + gn])  # BIT STRING: skip the unused-bits byte
    return subprocess.run(['openssl', 'dgst', '-sha256', '-verify', ca_pub, '-signature', t / 'sig', t / 'tbs'],
                          capture_output=True).returncode == 0


with tempfile.TemporaryDirectory() as t:
    t = Path(t)
    os.chmod(t, 0o700)
    for name, text in EXT.items():
        (t / f'{name}.ext').write_text(text)
    for k in ('root', 'host'):
        ssl('genpkey', '-algorithm', 'RSA', '-pkeyopt', 'rsa_keygen_bits:2048', '-out', t / f'{k}.key')
        ssl('pkey', '-in', t / f'{k}.key', '-pubout', '-out', t / f'{k}.pub')
    (t / 'device.rsapub').write_bytes(key)
    ssl('rsa', '-RSAPublicKey_in', '-in', t / 'device.rsapub', '-pubout', '-out', t / 'device.pub')
    # Valid from 30 days back: the phone's clock runs days behind the Mac's (24B156's logs on 2026-11-27 said 11/25), and its
    # TLS would refuse a certificate that isn't valid yet. Ten years from then, as libimobiledevice's.
    start = time.gmtime(time.time() - 30 * 86400)
    stop = time.gmtime(time.time() - 30 * 86400 + 3650 * 86400)
    common = ['-set_serial', '0', '-not_before', time.strftime('%Y%m%d%H%M%SZ', start),
              '-not_after', time.strftime('%Y%m%d%H%M%SZ', stop), '-sha256', '-subj', '/']
    ssl('x509', '-new', '-key', t / 'root.key', *common, '-extfile', t / 'root.ext', '-out', t / 'root.crt')
    for k in ('host', 'device'):
        ssl('x509', '-new', '-force_pubkey', t / f'{k}.pub', '-CA', t / 'root.crt', '-CAkey', t / 'root.key', *common,
            '-extfile', t / f'{k}.ext', '-out', t / f'{k}.crt')
    for k in ('root', 'host', 'device'):
        if not signed_by(t, t / f'{k}.crt', t / 'root.pub'):
            sys.exit(f'make-pair-record: the {k} certificate is not signed by the root key')
    pem = {k: (t / f'{k}.crt').read_bytes() for k in ('root', 'host', 'device')}
    priv = {k: (t / f'{k}.key').read_bytes() for k in ('root', 'host')}
    # the device certificate must carry the phone's own key
    got = subprocess.run(['openssl', 'x509', '-in', t / 'device.crt', '-noout', '-pubkey'], check=True, capture_output=True).stdout
    if got.strip() != (t / 'device.pub').read_bytes().strip():
        sys.exit('make-pair-record: the device certificate does not carry DevicePublicKey')

mac = {'DeviceCertificate': pem['device'], 'HostCertificate': pem['host'], 'HostID': host_id,
       'HostPrivateKey': priv['host'], 'RootCertificate': pem['root'], 'RootPrivateKey': priv['root'], 'SystemBUID': buid}
now = int(time.time())
phone = {'BootSessionWhenCreated': str(uuid.uuid4()).upper(), 'DeviceCertificate': pem['device'],
         'HostCertificate': pem['host'], 'HostID': host_id, 'RootCertificate': pem['root'], 'SystemBUID': buid,
         'TimeWhenCreated': 0, 'WallTimeWhenCreated': now}
fd = os.open(out / 'mac.plist', os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
os.write(fd, plistlib.dumps(mac))
os.close(fd)
(out / 'phone.plist').write_bytes(plistlib.dumps(phone))
sha = lambda b: hashlib.sha256(b).hexdigest()  # noqa: E731
report = {'host': h(host_id), 'device_key_sha256': sha(key), 'device_cert_sha256': sha(pem['device']),
          'mac_plist_sha256': sha((out / 'mac.plist').read_bytes()), 'phone_plist_sha256': sha((out / 'phone.plist').read_bytes()),
          'phone_record_name': '<HostID>.plist', 'created': now}
(out / 'report.json').write_text(json.dumps(report, indent=1) + '\n')
print(f'make-pair-record: {h(host_id)}; device certificate verifies against the root and carries DevicePublicKey '
      f'(key sha256 {sha(key)[:12]}); {out}/mac.plist (0600), {out}/phone.plist')
