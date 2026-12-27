#!/usr/bin/env python3
"""Stage UniXNU's Metal plugin for iOS 27 (24B156) and the trust bundle that admits it (docs/ios26-27.md, "M6 status").

    python3 scripts/build-gpu-plugin-ios.py OWNER_TRUST_IN OUT_DIR [--plugin DIR]

DIR is UniXNU's `build-adreno-metal-plugin.py --target ios27` output (default S9+/UniXNU/build/adreno-metal-plugin27): the
NativeAdrenoMetal.bundle (its executable and Turnip's libvulkan_freedreno.dylib, both arm64e, signed with 4K pages) and the
probe daemon adrenoprobed. OUT_DIR/root holds them at the paths they take below /private/var/ngpu on #30's Data volume
(addons/NativeAdrenoMetal.bundle, bin/adrenoprobed; the layout of UniXNU's make-gpu-addon.py), which the kernel's addon mount
shows over /System/Library/Extensions. Copying them there is a #30 write: the user's approval first.

OUT_DIR/owner-trust.bundle is OWNER_TRUST_IN (out/devtools-24B156/owner-trust.bundle, so the shell and the tools stay admitted)
plus one module with the plugin's CDHashes. Add its SHA-256 to the profile's trust_cache_sha256 and build the payload with
--trust-cache it. The code is arm64e, so the page-in rewriter needs it in its manifest too: run s9-code-ranges.py with
OUT_DIR/root as one more ROOT and stage the card with CODE_RANGES= that manifest.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

parser = argparse.ArgumentParser(usage=__doc__)
parser.add_argument('trust_in')
parser.add_argument('out')
parser.add_argument('--plugin')
opts = parser.parse_args()
trust_in, out = Path(opts.trust_in).resolve(), Path(opts.out).resolve()
project = next(d for d in Path(__file__).resolve().parents if (d / 'UniXNU/scripts/trust-append-module.py').is_file())
plugin = Path(opts.plugin).resolve() if opts.plugin else project / 'UniXNU/build/adreno-metal-plugin27'
bundle = plugin / 'NativeAdrenoMetal.bundle'
if not (bundle / 'NativeAdrenoMetal').is_file() or not (plugin / 'adrenoprobed').is_file():
    sys.exit(f'{plugin}: no NativeAdrenoMetal.bundle and adrenoprobed (build-adreno-metal-plugin.py --target ios27)')

root = out / 'root'
shutil.rmtree(root, ignore_errors=True)
(root / 'addons').mkdir(parents=True)
(root / 'bin').mkdir()
shutil.copytree(bundle, root / 'addons/NativeAdrenoMetal.bundle', symlinks=True)
shutil.copy2(plugin / 'adrenoprobed', root / 'bin/adrenoprobed')

hashes, files = {}, {}
for rel in ('addons/NativeAdrenoMetal.bundle/NativeAdrenoMetal', 'addons/NativeAdrenoMetal.bundle/libvulkan_freedreno.dylib',
            'bin/adrenoprobed'):
    target = root / rel
    subprocess.run(['codesign', '--verify', '--strict', target], check=True, capture_output=True)
    detail = subprocess.run(['codesign', '--display', '--verbose=4', target], check=True, capture_output=True, text=True).stderr
    if 'Architecture=arm64e' not in detail and 'arm64e' not in subprocess.run(['lipo', '-archs', target], capture_output=True,
                                                                              text=True).stdout:
        sys.exit(f'{rel} is not arm64e')
    if not re.search(r'^Page size=4096$', detail, re.M):
        sys.exit(f'{rel} is not signed with 4K pages')
    hashes[rel] = re.search(r'^CDHash=([0-9a-f]{40})$', detail, re.M)[1]
    files[rel] = hashlib.sha256(target.read_bytes()).hexdigest()

subprocess.run([sys.executable, project / 'UniXNU/scripts/trust-append-module.py', trust_in, out / 'owner-trust.bundle',
                *sorted(set(hashes.values()))], check=True)
bundle_sha = hashlib.sha256((out / 'owner-trust.bundle').read_bytes()).hexdigest()
(out / 'report.json').write_text(json.dumps({'trust_in': str(trust_in), 'plugin': str(plugin), 'bundle_sha256': bundle_sha,
                                              'cdhashes': hashes, 'sha256': files}, indent=2) + '\n')
print(f'{root}: {len(hashes)} plugin images; {out / "owner-trust.bundle"} sha256 {bundle_sha}')
