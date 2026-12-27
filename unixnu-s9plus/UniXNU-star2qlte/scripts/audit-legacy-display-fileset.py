#!/usr/bin/env python3
"""Write the IOMobileFramebufferLegacy class fixture of iOS 27.2.1 (24B156) that build-gop-legacy-display-fileset.py binds to.

    audit-legacy-display-fileset.py [--kernelcache KC] [--out package/legacy-display-24B156.json]

The reference is UniXNU-sheng's reviewed iPadOS 27.0.1 (24A446) fixture, package/legacy-display-24A446.json (scripts/ in
UniXNU-sheng e2dfffb). 24B156's kernelcache is stripped, so everything here is found in it by that fixture and then checked:

- The class vtable: the run of 379 pointers in IOMobileGraphicsFamily's __DATA_CONST whose signing diversities are the
  reference's (they are hashes of the mangled method names, so a slot keeps its diversity across builds). The pure slots are
  the ones that share a single target, and must be the reference's set.
- Its code: IOMobileGraphicsFamily is 24A446's moved as a whole (all but 5 of the 215 slot targets the two share sit at one
  distance, the 5 at 4 bytes less, all before 0xa28a390 in 24A446), so a reference function is found at the distance of its
  nearest mapped neighbour and must be a function start; the reference's byte checks must hold there.
- IOSurface: no slot reaches it, so its functions are found by the reference's byte checks, the one hit that keeps the
  reference's distances between them.
- The metaclass (slot 7, getMetaClass: adrp/add/ret), the constructor (it stores this vtable + 16), and the instance size,
  which the metaclass constructor passes in w3. It is 0x1de0 here, 8 more than 24A446's: no family code reads past 0x1dcc, so
  the owned subclass's own fields just start 8 bytes later; every field the backend uses is checked in the family's own code.

The fixture keeps the reference's layout (build-gop-legacy-display-27.py reads either) with collection_slide 0: a fileset
keeps the kexts at their kernelcache addresses.
"""
import argparse
import bisect
import collections
import hashlib
import json
from pathlib import Path
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
UNIXNU = ROOT.parents[1] / 'UniXNU' if (ROOT.parents[1] / 'UniXNU').is_dir() else ROOT.parent
sys.path.insert(0, str(UNIXNU / 'kits/XnuPrelink'))
from kc_image import Image  # noqa: E402
import capstone  # noqa: E402

parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
parser.add_argument('--kernelcache', default=str(UNIXNU / 'out/ipsw/24B156/kernelcache.decompressed'))
parser.add_argument('--reference', default=str(ROOT / 'package/legacy-display-24A446.json'))
parser.add_argument('--out', default=str(ROOT / 'package/legacy-display-24B156.json'))
args = parser.parse_args()
KC_SHA = '31bfa6e44934c0cfce3a1633eab90f27555cb285b6f417402965bcf8eca07a9e'
FAMILY, SURFACE = 'com.apple.iokit.IOMobileGraphicsFamily', 'com.apple.iokit.IOSurface'


def require(value, why):
    if not value:
        raise SystemExit('legacy display audit: ' + why)


raw = Path(args.kernelcache).read_bytes()
require(hashlib.sha256(raw).hexdigest() == KC_SHA, 'not the 24B156 kernelcache')
ref = json.loads(Path(args.reference).read_text())
require(ref['kernelcache_sha256'] == '38e6d9fa5f789b8228f4617ef4c6d2a3fd8ab564abdc9b62920f1db53fc1780a', 'not the 24A446 reference')
RS = int(ref['collection_slide'], 16)
top = Image(raw)
fam, sur = (Image(raw, top.entries[n][1]) for n in (FAMILY, SURFACE))
fixups = top.fixups()
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
md.skipdata = True


def segment(image, name):
    return next(s for s in image.segments if s['name'] == name)


def text(image):
    s = segment(image, '__TEXT_EXEC')
    return s['va'], image.read(s['va'], s['filesize'])


starts = sorted(set(fam.function_starts()) | set(sur.function_starts()))


def body(image, va):
    end = starts[bisect.bisect(starts, va)]
    return list(md.disasm(image.read(va, end - va), va))


# The vtable
want = [int(d, 16) for _, d in ref['slots']]
n = len(want)
data = segment(fam, '__DATA_CONST')
best = max((sum(1 for i, w in enumerate(want) if s + 8 * i in fixups and fixups[s + 8 * i][3] == w), s)
           for s in fixups if data['va'] <= s < data['va'] + data['size'] and fixups[s][1])
matched, vptr = best
targets = [fixups[vptr + 8 * i][0] for i in range(n)]
require(all(vptr + 8 * i in fixups for i in range(n)) and vptr + 8 * n not in fixups, f'a {n}-entry vtable')
pure_target, count = collections.Counter(targets).most_common(1)[0]
pure = [i for i, t in enumerate(targets) if t == pure_target]
ref_targets = [int(t, 16) for t, _ in ref['slots']]
ref_pure = [i for i, t in enumerate(ref_targets) if t == ref_targets[214]]
require(pure == ref_pure, f'pure slots {pure}, the reference has {ref_pure}')
differ = [i for i in range(n) if fixups[vptr + 8 * i][3] != want[i]]
# The reference's diversity for a pure slot is the one its callers authenticate with (caller_diversity), not the family's entry.
require(set(differ) <= set(int(s) for s in ref.get('caller_diversity', {})), f'diversities differ at {differ}')
print(f'vtable {vptr - 16:#x} (+16 {vptr:#x}): {n} slots, {matched} diversities as 24A446, pure {pure}')

# Code: the reference's slot targets, paired with 24B156's
fam_text = text(fam)
pairs = sorted({(ref_targets[i] + RS, targets[i]) for i in range(n)
                if fam_text[0] <= targets[i] < fam_text[0] + len(fam_text[1])})
distances = collections.Counter(o - r for r, o in pairs)
print('family distances:', ', '.join(f'{d:#x} x{c}' for d, c in distances.most_common()))
require(len(distances) <= 2 and distances.most_common(1)[0][1] >= len(pairs) - 8, 'IOMobileGraphicsFamily moved as a whole')


def family_address(ref_va):
    va = ref_va + RS
    i = bisect.bisect(pairs, (va, 1 << 64))
    neighbours = [p for p in (pairs[i - 1] if i else None, pairs[i] if i < len(pairs) else None) if p]
    near = min(neighbours, key=lambda p: abs(p[0] - va))
    return va + near[1] - near[0]


checks = {int(va, 16) + RS: bytes.fromhex(pattern) for va, pattern in ref['checks']}


def check(ref_va, ours):
    pattern = checks.get(ref_va + RS)
    if pattern is not None:
        for image in (fam, sur):
            try:
                require(image.read(ours, len(pattern)) == pattern, f'check at {ours:#x}')
                return True
            except ValueError:
                pass
        require(False, f'check at {ours:#x} unmapped')
    return False


# IOSurface: the reference's checks, each pattern's hits, the one hit keeping the reference's distances
surface_va, surface_code = text(sur)
surface_names = [k for k in ref['bindings'] if k.startswith('_native_legacy_surface_')]


def hits(pattern):
    found, at = [], surface_code.find(pattern)
    while at >= 0:
        if at % 4 == 0:
            found.append(surface_va + at)
        at = surface_code.find(pattern, at + 1)
    return found


anchor = int(ref['bindings']['_native_legacy_surface_descriptor'], 16) + RS
surface_distance = None
for hit in hits(checks[anchor]):
    d = hit - anchor
    if all(int(ref['bindings'][k], 16) + RS + d in hits(checks[int(ref['bindings'][k], 16) + RS]) for k in surface_names):
        require(surface_distance is None, 'one IOSurface placement')
        surface_distance = d
require(surface_distance is not None, 'the IOSurface functions')
print(f'IOSurface distance {surface_distance:#x}')

bindings = {}
for name, value in ref['bindings'].items():
    rva = int(value, 16)
    if name.startswith('_native_legacy_surface_'):
        ours = rva + RS + surface_distance
    elif name in ('__ZN25IOMobileFramebufferLegacy10gMetaClassE', '__ZTV25IOMobileFramebufferLegacy'):
        continue
    else:
        ours = family_address(rva)
    require(ours in starts, f'{name} at {ours:#x} is not a function start')
    check(rva, ours)
    bindings[name] = ours
for va, pattern in checks.items():
    if not any(int(v, 16) + RS == va for v in ref['bindings'].values()):
        ours = family_address(va - RS)
        require(fam.read(ours, len(pattern)) == pattern, f'family check {va:#x} at {ours:#x}')

# The vtable symbol, the metaclass and the constructor
bindings['__ZTV25IOMobileFramebufferLegacy'] = vptr - 16
meta = body(fam, targets[7])
require([i.mnemonic for i in meta[:4]] == ['bti', 'adrp', 'add', 'ret'], 'getMetaClass is adrp/add/ret')
metaclass = int(meta[1].op_str.split('#')[1], 16) + int(meta[2].op_str.split('#')[1], 16)
bindings['__ZN25IOMobileFramebufferLegacy10gMetaClassE'] = metaclass
c2 = body(fam, bindings['__ZN25IOMobileFramebufferLegacyC2EPK11OSMetaClass'])
pages = [i for i in c2 if i.mnemonic == 'adrp']
require(pages and int(pages[0].op_str.split('#')[1], 16) + int(c2[c2.index(pages[0]) + 1].op_str.split('#')[1], 16) == vptr - 16
        and c2[c2.index(pages[0]) + 2].op_str.endswith('#0x10'), 'the constructor stores this vtable + 16')
size = None
fva, fcode = fam_text
ins = list(md.disasm(fcode, fva))
for k, i in enumerate(ins):
    if (i.mnemonic == 'adrp' and k + 6 < len(ins) and ins[k + 1].mnemonic == 'add' and
            int(i.op_str.split('#')[1], 16) + int(ins[k + 1].op_str.split('#')[1], 16) == metaclass):
        for j in ins[k + 2:k + 8]:
            if j.mnemonic == 'mov' and j.op_str.startswith('w3, #'):
                require(size is None, 'one metaclass constructor')
                size = int(j.op_str.split('#')[1], 16)
            if j.mnemonic == 'bl':
                break
require(size, 'the instance size')
print(f'metaclass {metaclass:#x}, instance size {size:#x} (24A446 {ref["instance_size"]})')

# Fields: every display field the backend uses, in the family's own code
reads = collections.Counter(int(m, 16) for i in ins for m in re.findall(r'\[x\d+, #0x([0-9a-f]+)\]', i.op_str))
D = ref['display']
for name, offset in D.items():
    require(reads[offset] > 0, f'display field {name} ({offset:#x}) is used by the family')
require(max(o for o in reads if o < 0x4000) < size, 'no family field past the instance')
dims = body(fam, targets[ref['methods']['getDisplayDimensions']])
require({D['width'], D['height']} <= {int(m, 16) for i in dims for m in re.findall(r'#0x([0-9a-f]+)\]', i.op_str)},
        'getDisplayDimensions reads width and height')
vsync = body(fam, bindings['_native_legacy_vsync_notify'])
require(any(f'#{D["vsync_clients"]:#x}]' in i.op_str for i in vsync), 'the vsync sender walks its client queue')
for name, offset in ref['request'].items():
    require(any(f'#{offset:#x}' in i.op_str for i in ins) or name == 'options', f'request field {name} ({offset:#x})')

fixture = dict(ref)
fixture.update(
    kernelcache_sha256=KC_SHA, collection_slide='0x0', vtable=f'{vptr:#x}', instance_size=f'{size:#x}',
    slots=[[f'{targets[i]:#x}', f'{(fixups[vptr + 8 * i][3] if i not in pure or str(i) not in ref.get("caller_diversity", {}) else want[i]):#x}']
           for i in range(n)],
    bindings={k: f'{v:#x}' for k, v in sorted(bindings.items())},
    checks=[[f'{bindings[k]:#x}' if k in bindings else f'{family_address(int(va, 16)):#x}', p] for va, p in ref['checks']
            for k in [next((b for b, v in ref['bindings'].items() if v == va), None)]],
    family_text=[f'{fva:#x}', f'{fva + len(fcode):#x}'],
    pure_target=f'{pure_target:#x}',
    reference=dict(build='24A446', fixture='legacy-display-24A446.json', family_distances={f'{d:#x}': c for d, c in distances.items()},
                   surface_distance=f'{surface_distance:#x}'))
Path(args.out).write_text(json.dumps(fixture, indent=1) + '\n')
print(f'wrote {args.out}')
