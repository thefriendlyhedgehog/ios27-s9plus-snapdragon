#!/usr/bin/env python3
"""Write the AppleUSBXDCI class fixture of iOS 27.2.1 (24B156) that build-sdm845-ufs-probe.py --fileset binds Sdm845Dwc3 to.

    audit-usb-xdci-fileset.py [--kernelcache KC] [--out package/usb-xdci-24B156.json]

The reference is UniXNU-sheng's reviewed iPadOS 27.0.1 (24A446) fixture, scripts/usb-xdci-24A446.json (280 slots with their signing
diversities), and its QcomDwc3 port, whose slot macros (build-gop-legacy-display-27.py) say which slot is which. 24B156's kernelcache
is stripped, so everything is found by that fixture and then checked, as audit-hid-device-fileset.py does for IOHIDDevice:

- The vtable: the table in AppleUSBXDCI's __DATA_CONST with all 280 of the reference's diversities and its pure slots
  (179, 267, 268, 269, 270, 277, 278: the hooks an SoC subclass supplies).
- The IOService slots AppleUSBXDCI or IOUSBDeviceController override (targets in either kext's text): sheng's header's list.
- The metaclass (slot 7), the constructor AppleUSBXDCI(const OSMetaClass *) (calls IOUSBDeviceController's with the x1 it was
  given, stores this vtable + 16), the destructor (the function before getMetaClass, a tail call through the stub after the
  constructor's), and the instance size from the metaclass constructor (w3): 0x2650, as 24A446.
- The fields an SoC subclass sets: 24B156's own AppleUSBXDCIARM stores its register map at +0x448 and the mapped address at
  +0x450 in start, and AppleUSBXDCI reads the parameter block at +0x2628 and the periodic count at +0x58c (QcomDwc3's offsets).

A fileset keeps the kexts at their kernelcache addresses, so collection_slide is 0.
"""
import argparse
import collections
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
UNIXNU = ROOT.parents[1] / 'UniXNU' if (ROOT.parents[1] / 'UniXNU').is_dir() else ROOT.parent
sys.path.insert(0, str(UNIXNU / 'kits/XnuPrelink'))
from kc_image import Image  # noqa: E402
import capstone  # noqa: E402

parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
parser.add_argument('--kernelcache', default=str(UNIXNU / 'out/ipsw/24B156/kernelcache.decompressed'))
parser.add_argument('--reference', default=str(ROOT.parents[1] / 'unixnu-ref/sheng/scripts/usb-xdci-24A446.json'))
parser.add_argument('--out', default=str(ROOT / 'package/usb-xdci-24B156.json'))
args = parser.parse_args()
KC_SHA = '31bfa6e44934c0cfce3a1633eab90f27555cb285b6f417402965bcf8eca07a9e'
XDCI, FAMILY, ARM = 'com.apple.driver.AppleUSBXDCI', 'com.apple.iokit.IOUSBDeviceFamily', 'com.apple.driver.AppleUSBXDCIARM'
PURE = [179, 267, 268, 269, 270, 277, 278]
OVERRIDES = [0, 1, 7, 14, 21, 44, 86, 87, 94, 111, 117, 155, 156, 157, 159, 160]
# Sheng's QcomDwc3 macros for 24A446 (build-gop-legacy-display-27.py), with gen-usb27-abi.py's signatures
MACROS = {179: ('XDCI_KEEP_CONFIGURATIONS', 'bool', ''), 227: ('XDCI_DESIRED_POWER', 'uint32_t', ''),
          267: ('XDCI_TRANSPORT_ACTIVE', 'bool', ''), 268: ('XDCI_POWER_ON', 'IOReturn', ''), 269: ('XDCI_POWER_OFF', 'IOReturn', ''),
          270: ('XDCI_PARAMETERS', 'void', ''), 275: ('XDCI_CONTROLLER_RESET', 'IOReturn', ''),
          276: ('XDCI_SLOT_276', 'uint32_t', ''), 277: ('XDCI_PERIODIC_USAGE', 'uint32_t', ''),
          278: ('XDCI_PERIODIC_SET', 'void', 'uint32_t')}


def require(value, why):
    if not value:
        raise SystemExit('USB XDCI audit: ' + why)


raw = Path(args.kernelcache).read_bytes()
require(hashlib.sha256(raw).hexdigest() == KC_SHA, 'not the 24B156 kernelcache')
ref = json.loads(Path(args.reference).read_text())
require(ref['kernelcache_sha256'] == '38e6d9fa5f789b8228f4617ef4c6d2a3fd8ab564abdc9b62920f1db53fc1780a', 'not the 24A446 reference')
require(ref['instance_size'] == '0x2650', 'the 24A446 reference')
top = Image(raw)
images = {n: Image(raw, top.entries[n][1]) for n in (XDCI, FAMILY, ARM)}
fixups = top.fixups()
count = collections.Counter(f[0] for f in fixups.values())
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
md.skipdata = True


def segment(image, name):
    return next(s for s in image.segments if s['name'] == name)


xdci = images[XDCI]
data = segment(xdci, '__DATA_CONST')
texts = {n: segment(i, '__TEXT_EXEC') for n, i in images.items()}
in_text = lambda n, va: texts[n]['va'] <= va < texts[n]['va'] + texts[n]['size']  # noqa: E731
starts = sorted(xdci.function_starts())


def disasm(image, name):
    s = texts[name]
    return list(md.disasm(image.read(s['va'], s['filesize']), s['va']))


def page_add(ins, k):
    i, j = ins[k], ins[k + 1]
    if i.mnemonic != 'adrp' or j.mnemonic != 'add' or j.op_str.split(',')[1].strip() != i.op_str.split(',')[0]:
        return None
    return int(i.op_str.split('#')[1], 16) + int(j.op_str.split('#')[1], 16)


# The vtable
want = [int(d, 16) for _, d in ref['slots']]
N = len(want)
require(N == 280, '280 reference slots')
found = []
for s in fixups:
    if data['va'] <= s < data['va'] + data['size'] and s - 8 not in fixups and fixups[s][1]:
        if all(s + 8 * i in fixups and fixups[s + 8 * i][3] == w for i, w in enumerate(want)) and s + 8 * N not in fixups:
            targets = [fixups[s + 8 * i][0] for i in range(N)]
            pure_target = targets[PURE[0]]
            if [i for i in range(N) if targets[i] == pure_target] == PURE and count[pure_target] > 100:
                found.append(s)
require(len(found) == 1, f'one AppleUSBXDCI vtable with the reference diversities and pure slots, found {len(found)}')
vptr = found[0]
targets = [fixups[vptr + 8 * i][0] for i in range(N)]
pure_target = targets[PURE[0]]
print(f'AppleUSBXDCI vtable {vptr - 16:#x} (+16 {vptr:#x}): {N} slots as 24A446, pure {PURE} -> {pure_target:#x}')
overrides = [i for i in range(168) if in_text(XDCI, targets[i]) or in_text(FAMILY, targets[i])]
require(overrides == OVERRIDES, f'IOService overrides {overrides}, sheng\'s header has {OVERRIDES}')
print('IOService slots overridden:', overrides)

# The metaclass, constructor, destructor and instance size
ins = disasm(xdci, XDCI)
at = {i.address: k for k, i in enumerate(ins)}
meta_code = ins[at[targets[7]]:at[targets[7]] + 4]
require([i.mnemonic for i in meta_code] == ['bti', 'adrp', 'add', 'ret'], 'getMetaClass is adrp/add/ret')
metaclass = page_add(meta_code, 1)
size, constructors = None, set()
for k in range(len(ins) - 8):
    v = page_add(ins, k)
    if v == metaclass and ins[k].op_str.startswith('x0,'):
        for j in ins[k + 2:k + 8]:
            if j.mnemonic == 'mov' and j.op_str.startswith('w3, #'):
                require(size is None, 'one metaclass constructor')
                size = int(j.op_str.split('#')[1], 16)
            if j.mnemonic == 'bl':
                break
    if v == vptr - 16 and ins[k + 2].mnemonic == 'add' and ins[k + 2].op_str.endswith('#0x10'):
        constructors.add(starts[next(n for n in range(len(starts)) if starts[n] > ins[k].address) - 1])
require(size == 0x2650, f'instance size {size}')
c2 = None
for start in sorted(constructors):
    body = ins[at[start]:at[start] + 12]
    call = next((i for i in body if i.mnemonic == 'bl'), None)
    if call and not any(i.op_str.startswith(('x1,', 'w1,')) for i in body[:body.index(call)]):
        require(c2 is None, 'one AppleUSBXDCI(const OSMetaClass *)')
        c2, super_c2 = start, int(call.op_str.lstrip('#'), 16)
require(c2, 'the protected constructor')
d2 = targets[7] - 8
d2_code = ins[at[d2]:at[d2] + 2]
require(d2 in starts and [i.mnemonic for i in d2_code] == ['bti', 'b'] and int(d2_code[1].op_str.lstrip('#'), 16) == super_c2 + 0x10,
        'the destructor: before getMetaClass, a tail call through the stub after the constructor\'s')
print(f'metaclass {metaclass:#x}, instance size {size:#x}, C2 {c2:#x}, D2 {d2:#x}')

# The fields: AppleUSBXDCIARM's start stores the map and its address; AppleUSBXDCI reads the parameters and the periodic count
arm_stores = collections.Counter(i.op_str.split('#')[-1].rstrip(']') for i in disasm(images[ARM], ARM)
                                 if i.mnemonic == 'str' and i.op_str.startswith('x') and '[x' in i.op_str and '#0x' in i.op_str)
xdci_loads = collections.Counter(i.op_str.split('#')[-1].rstrip(']') for i in ins
                                 if i.mnemonic == 'ldr' and '[x' in i.op_str and '#0x' in i.op_str)
require(arm_stores['0x448'] and arm_stores['0x450'], 'AppleUSBXDCIARM stores the register map at +0x448 and +0x450')
require(xdci_loads['0x450'] and xdci_loads['0x2628'] and xdci_loads['0x58c'], 'AppleUSBXDCI reads +0x450, +0x2628 and +0x58c')
print(f'fields: AppleUSBXDCIARM stores +0x448 x{arm_stores["0x448"]}, +0x450 x{arm_stores["0x450"]}; AppleUSBXDCI reads +0x450 '
      f'x{xdci_loads["0x450"]}, +0x2628 x{xdci_loads["0x2628"]}, +0x58c x{xdci_loads["0x58c"]}')

fixture = {
    'kernelcache_sha256': KC_SHA, 'collection_slide': '0x0', 'reference_sha256': ref['kernelcache_sha256'],
    'vtable': hex(vptr - 16), 'instance_size': hex(size), 'pure_target': hex(pure_target), 'pure_slots': PURE,
    'slots': [[hex(t), hex(fixups[vptr + 8 * i][3])] for i, t in enumerate(targets)],
    'service_overrides': overrides,
    'family_text': [[hex(texts[n]['va']), hex(texts[n]['va'] + texts[n]['size'])] for n in (XDCI, FAMILY)],
    'macros': {str(k): {'name': m, 'returns': r, 'parameters': p} for k, (m, r, p) in MACROS.items()},
    'fields': {'map': '0x448', 'map_address': '0x450', 'parameters': '0x2628', 'periodic': '0x58c'},
    'bindings': {'__ZN12AppleUSBXDCIC2EPK11OSMetaClass': hex(c2), '__ZN12AppleUSBXDCID2Ev': hex(d2),
                 '__ZN12AppleUSBXDCI10gMetaClassE': hex(metaclass), '__ZTV12AppleUSBXDCI': hex(vptr - 16)}}
Path(args.out).write_text(json.dumps(fixture, indent=1) + '\n')
print('wrote', args.out)
