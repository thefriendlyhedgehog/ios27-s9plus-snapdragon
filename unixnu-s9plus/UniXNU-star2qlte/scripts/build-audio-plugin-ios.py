#!/usr/bin/env python3
"""Build iOS 27's audio plug-in for the S9+'s speakers (package/s9audio) and the trust bundle that admits it.

    python3 scripts/build-audio-plugin-ios.py OWNER_TRUST_IN OUT_DIR

OUT_DIR/root/hal/S9Audio.driver goes to /private/var/ngpu/hal on #30's Data volume (a #30 write: the user's approval first); with s9adsp=5 the kernel shows
that folder beside Apple's plug-ins in /System/Library/Audio/Plug-Ins/HAL. OUT_DIR/owner-trust.bundle is OWNER_TRUST_IN plus the plug-in's CDHash: add its
SHA-256 to the profile's trust_cache_sha256 and build the payload with --trust-cache it. The code is arm64e, so run s9-code-ranges.py with OUT_DIR/root as one
more ROOT. The plug-in is tested on the Mac first (host-test.c).
"""
import hashlib, json, re, shutil, subprocess, sys, tempfile
from pathlib import Path
if len(sys.argv) != 3:
    sys.exit(__doc__)
trust_in, out = (Path(a).resolve() for a in sys.argv[1:])
board = Path(__file__).resolve().parents[1]
project = next(d for d in board.parents if (d / 'UniXNU/scripts/trust-append-module.py').is_file())
src = board / 'package/s9audio'
with tempfile.TemporaryDirectory() as tmp:
    test = Path(tmp) / 'host-test'
    subprocess.run(['xcrun', 'clang', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined', src / 'host-test.c', '-framework', 'CoreFoundation', '-framework', 'IOKit', '-o', test], check=True)
    subprocess.run([test], check=True, stdout=subprocess.DEVNULL)
bundle = out / 'root/hal/S9Audio.driver'
shutil.rmtree(out / 'root', ignore_errors=True)
bundle.mkdir(parents=True)
shutil.copyfile(src / 'Info.plist', bundle / 'Info.plist')
subprocess.run(['xcrun', '--sdk', 'iphoneos', 'clang', '-target', 'arm64e-apple-ios27.0', '-O2', '-Wall', '-Wextra', '-Werror', '-fvisibility=hidden', '-bundle',
                '-framework', 'CoreFoundation', '-framework', 'IOKit', src / 'S9AudioPlugIn.c', '-o', bundle / 'S9Audio'], check=True)
subprocess.run(['codesign', '--force', '--sign', '-', '--pagesize', '4096', '--identifier', 'org.blu-sharky.S9Audio', bundle], check=True, capture_output=True)
subprocess.run(['codesign', '--verify', '--strict', bundle], check=True)
detail = subprocess.run(['codesign', '--display', '--verbose=4', bundle], check=True, capture_output=True, text=True).stderr
assert re.search(r'^Page size=4096$', detail, re.M)
cdhash = re.search(r'^CDHash=([0-9a-f]{40})$', detail, re.M)[1]
subprocess.run([sys.executable, project / 'UniXNU/scripts/trust-append-module.py', trust_in, out / 'owner-trust.bundle', cdhash], check=True)
sha = hashlib.sha256((out / 'owner-trust.bundle').read_bytes()).hexdigest()
(out / 'report.json').write_text(json.dumps({'trust_in': str(trust_in), 'bundle_sha256': sha, 'cdhash': cdhash}, indent=2) + '\n')
print(f'{bundle}: CDHash {cdhash}; {out / "owner-trust.bundle"} sha256 {sha}')
