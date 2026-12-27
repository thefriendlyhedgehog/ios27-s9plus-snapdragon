#!/usr/bin/env python3
"""Build the daemon stand-in (package/absentd-ios.c, UniXNU's scripts/absent-service/absentd.c with plain Mach) for iPadOS 17.7.11
on this board, and the owner trust bundle that admits it.

    python3 scripts/build-absentd-ios.py OWNER_TRUST_IN OUT_DIR

OUT_DIR/bin/unixnu-absentd is arm64, signed ad hoc with 4K pages and com.apple.private.security.no-container (the board's kernel validates 4K code pages, as for Turnip and
the Metal plugin), and OUT_DIR/owner-trust.bundle is OWNER_TRUST_IN with one more module holding its CDHash
(UniXNU/scripts/trust-append-module.py), with launch-constraint category 1 as a launchd daemon's. The kernel's deny-exec patch (patches/xnu/s9-deny-exec.patch) runs the stand-in, at
/private/var/ngpu/bin/unixnu-absentd on the Data volume, in place of each daemon named by deny-exec=. It checks in the job's Mach
services and destroys every message, so a client fails at once instead of waiting on a daemon that never answers.

Why (m5-usb3e): fairplayd.A2 exits at once on this board (status 0, respawned every few seconds) without answering its queue,
so lockdownd waits in FairPlayInitContext (create_cesm_context, called by lockstart_local) forever. It never pings configd,
configd never sets the USB device description, and IOUSBDeviceController never goes on the bus.
"""
import hashlib
import json
import plistlib
import re
import struct
import subprocess
import sys
from pathlib import Path

if len(sys.argv) != 3:
    sys.exit(__doc__)
trust_in, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
board = Path(__file__).resolve().parents[1]
project = next(d for d in board.parents if (d / 'UniXNU').is_dir())
source = board / 'package/absentd-ios.c'
(out / 'bin').mkdir(parents=True, exist_ok=True)
binary = out / 'bin/unixnu-absentd'
sdk = subprocess.check_output(['xcrun', '--sdk', 'iphoneos', '--show-sdk-path'], text=True).strip()
subprocess.run(['xcrun', 'clang', '-target', 'arm64-apple-ios17.0', '-isysroot', sdk, '-Os', '-Wall', '-Wextra', '-Werror',
                '-fblocks', '-framework', 'CoreFoundation', '-o', binary, source], check=True)
# m5-usb3j: without it the platform sandbox refuses the exec itself (mac_vnode_check_exec, EPERM): a binary on the Data volume outside
# an app container needs no-container, as adrenoprobed has (UniXNU's build-adreno-metal-plugin.py).
entitlements = out / 'absentd-entitlements.plist'
entitlements.write_bytes(plistlib.dumps({'com.apple.private.security.no-container': True}))
subprocess.run(['codesign', '--force', '--sign', '-', '--pagesize', '4096', '--identifier', 'org.unixnu.absentd',
                '--entitlements', entitlements, binary], check=True)
subprocess.run(['codesign', '--verify', '--strict', binary], check=True)
detail = subprocess.run(['codesign', '--display', '--verbose=4', binary], check=True, capture_output=True, text=True).stderr
match = re.search(r'^CDHash=([0-9a-f]{40})$', detail, re.M)
if not match:
    raise SystemExit('the signed stand-in has no CDHash')
subprocess.run([sys.executable, project / 'UniXNU/scripts/trust-append-module.py', trust_in, out / 'owner-trust.bundle', match[1]],
               check=True)
# m5-usb3m: AMFI kills a system service whose trust entry has launch-constraint category 0 ("Launch Constraint Violation ... launch
# type 1"). The stand-in runs as a launchd daemon's job, so its entry gets category 1, which fairplayd.A2's has in the IPSW module.
# A version-2 entry is the CDHash (20 bytes), hash type, flags, constraint category and a reserved byte.
bundle = bytearray((out / 'owner-trust.bundle').read_bytes())
count = struct.unpack_from('<I', bundle)[0]
last = struct.unpack_from('<I', bundle, 4 + 4 * (count - 1))[0]
assert struct.unpack_from('<I', bundle, last)[0] == 2 and struct.unpack_from('<I', bundle, last + 20)[0] == 1
assert bundle[last + 24:last + 44] == bytes.fromhex(match[1]) and bundle[last + 46] == 0
bundle[last + 46] = 1
(out / 'owner-trust.bundle').write_bytes(bundle)
(out / 'report.json').write_text(json.dumps({'cdhash': match[1], 'trust_in': str(trust_in),
    'files': {'bin/unixnu-absentd': hashlib.sha256(binary.read_bytes()).hexdigest()}}, indent=2) + '\n')
print(f'{binary}: CDHash {match[1]}')
