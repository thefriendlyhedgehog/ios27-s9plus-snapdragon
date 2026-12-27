#!/usr/bin/env python3
"""Write the IOHIDDevice class fixture of iOS 27.2.1 (24B156) that build-gop-legacy-display-fileset.py binds ShengHidInput to.

    audit-hid-device-fileset.py [--kernelcache KC] [--out package/hid-device-24B156.json]

The reference is UniXNU-sheng's reviewed iPadOS 27.0.1 (24A446) fixture, scripts/hid-device-24A446.json (207 slots, each with its
signing diversity: a hash of the slot's mangled method name, so a slot keeps it across builds). 24B156's kernelcache is stripped, so
everything is found by that fixture and then checked:

- The vtable: the run of pointers in IOHIDFamily's __DATA_CONST whose diversities are all 207 of the reference's. Two subclasses
  that add no virtuals share them; IOHIDDevice's own is the one whose slot 180 is still pure.
- The slots NativeHidInput.cpp names (171 newTransportString, 173 newProductString, 180 newReportDescriptor, 181 handleReport):
  each one's diversity is the discriminator of that method's mangled name, and no other slot has it. Slot 180 is the one pure
  slot (its target is __cxa_pure_virtual, which many other vtables of the collection share).
- The IOService slots IOHIDDevice overrides: those whose target lies in IOHIDFamily's text. 24B156 overrides didTerminate (77)
  as well as 21H461's eighteen.
- The metaclass (slot 7, getMetaClass: adrp/add/ret); the constructor IOHIDDevice(const OSMetaClass *), which calls IOService's
  with the metaclass it was given and stores this vtable + 16; the destructor, the function before getMetaClass (the class is
  abstract, so slots 0 and 1 are traps); and the instance size, which the metaclass constructor passes in w3: 0xd0, as on
  24A446 and 21H461.
- NativeHidInput's edge wrapper (int-163) indexes IOHIDEventDriver's vtable (220 slots, dispatchEvent at 198) and IOHIDEvent's
  (getType 18, getIntegerValue 23, setIntegerValue 24, getFixedValue 25) by number: those tables must have the 24A446 diversities
  NativeHidInput.cpp lists (kSlotDiversity and kDiv*).

A fileset keeps the kexts at their kernelcache addresses, so collection_slide is 0.
"""
import argparse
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
parser.add_argument('--reference', default=str(ROOT.parents[1] / 'unixnu-ref/sheng/scripts/hid-device-24A446.json'))
parser.add_argument('--driver', default=str(UNIXNU / 'drivers/ShengHidInput/NativeHidInput.cpp'))
parser.add_argument('--out', default=str(ROOT / 'package/hid-device-24B156.json'))
args = parser.parse_args()
KC_SHA = '31bfa6e44934c0cfce3a1633eab90f27555cb285b6f417402965bcf8eca07a9e'
FAMILY = 'com.apple.iokit.IOHIDFamily'


def require(value, why):
    if not value:
        raise SystemExit('HID device audit: ' + why)


def discriminator(name):
    """clang's ptrauth_string_discriminator: SipHash-2-4 with the fixed key, modulo 0xffff, plus one."""
    mask = (1 << 64) - 1
    rotl = lambda x, b: ((x << b) | (x >> (64 - b))) & mask  # noqa: E731
    k0, k1 = struct.unpack('<2Q', bytes([0xb5, 0xd4, 0xc9, 0xeb, 0x79, 0x10, 0x4a, 0x79, 0x6f, 0xec, 0x8b, 0x1b, 0x42, 0x87, 0x81, 0xd4]))
    v = [0x736f6d6570736575 ^ k0, 0x646f72616e646f6d ^ k1, 0x6c7967656e657261 ^ k0, 0x7465646279746573 ^ k1]

    def rounds(n):
        for _ in range(n):
            v[0] = (v[0] + v[1]) & mask; v[1] = rotl(v[1], 13) ^ v[0]; v[0] = rotl(v[0], 32)
            v[2] = (v[2] + v[3]) & mask; v[3] = rotl(v[3], 16) ^ v[2]
            v[0] = (v[0] + v[3]) & mask; v[3] = rotl(v[3], 21) ^ v[0]
            v[2] = (v[2] + v[1]) & mask; v[1] = rotl(v[1], 17) ^ v[2]; v[2] = rotl(v[2], 32)
    data = name.encode()
    full = len(data) & ~7
    for i in range(0, full, 8):
        m = struct.unpack_from('<Q', data, i)[0]
        v[3] ^= m; rounds(2); v[0] ^= m
    b = len(data) << 56 & mask
    for i, c in enumerate(data[full:]):
        b |= c << (8 * i)
    v[3] ^= b; rounds(2); v[0] ^= b; v[2] ^= 0xff; rounds(4)
    return (v[0] ^ v[1] ^ v[2] ^ v[3]) % 0xffff + 1


raw = Path(args.kernelcache).read_bytes()
require(hashlib.sha256(raw).hexdigest() == KC_SHA, 'not the 24B156 kernelcache')
ref = json.loads(Path(args.reference).read_text())
require(ref['kernelcache_sha256'] == '38e6d9fa5f789b8228f4617ef4c6d2a3fd8ab564abdc9b62920f1db53fc1780a', 'not the 24A446 reference')
top = Image(raw)
fam = Image(raw, top.entries[FAMILY][1])
fixups = top.fixups()
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
md.skipdata = True


def segment(name):
    return next(s for s in fam.segments if s['name'] == name)


data, text = segment('__DATA_CONST'), segment('__TEXT_EXEC')
in_text = lambda va: text['va'] <= va < text['va'] + text['size']  # noqa: E731
starts = sorted(fam.function_starts())


def table(want):
    """The vtable in IOHIDFamily's __DATA_CONST whose first len(want) diversities are want: (address of slot 0, run length)."""
    found = []
    for s in fixups:
        if data['va'] <= s < data['va'] + data['size'] and s - 8 not in fixups and fixups[s][1]:
            if all(s + 8 * i in fixups and fixups[s + 8 * i][3] == w for i, w in enumerate(want)):
                n = 0
                while s + 8 * n in fixups:
                    n += 1
                found.append((s, n))
    return found


def code(va, count):
    return list(md.disasm(fam.read(va, 4 * count), va))


def page_add(ins, k):
    """adrp at k with its add after it: the address, or None."""
    i, j = ins[k], ins[k + 1]
    if i.mnemonic != 'adrp' or j.mnemonic != 'add' or j.op_str.split(',')[1].strip() != i.op_str.split(',')[0]:
        return None
    return int(i.op_str.split('#')[1], 16) + int(j.op_str.split('#')[1], 16)


# The vtable
want = [int(d, 16) for _, d in ref['slots']]
N = len(want)
# Subclasses that add no virtuals share all 207 (IOHIDDevice and two others here); IOHIDDevice's own is the one whose slot 180
# (newReportDescriptor) is still pure: its target lies outside the family's text and many vtables of the collection share it
count = collections.Counter(f[0] for f in fixups.values())
found = [(s, n) for s, n in table(want) if not (text['va'] <= fixups[s + 8 * 180][0] < text['va'] + text['size'])
         and count[fixups[s + 8 * 180][0]] > 100]
require(len(found) == 1, f'one IOHIDDevice vtable with the reference diversities and a pure slot 180, found {len(found)}')
vptr, run_length = found[0]
targets = [fixups[vptr + 8 * i][0] for i in range(N)]
print(f'IOHIDDevice vtable {vptr - 16:#x} (+16 {vptr:#x}): {N} slots as 24A446 (the fixup run is {run_length} long)')

# The named slots, by the discriminators of their mangled names
NAMED = {171: '_ZNK11IOHIDDevice18newTransportStringEv', 173: '_ZNK11IOHIDDevice16newProductStringEv',
         180: '_ZNK11IOHIDDevice19newReportDescriptorEPP18IOMemoryDescriptor',
         181: '_ZN11IOHIDDevice12handleReportEP18IOMemoryDescriptor15IOHIDReportTypej'}
for slot, name in NAMED.items():
    d = discriminator(name)
    require([i for i in range(N) if want[i] == d] == [slot], f'slot {slot} is {name}')
pure_target = targets[180]
shared = count[pure_target]
require(not in_text(pure_target) and shared > 100 and targets.count(pure_target) == 1, 'slot 180 is the one pure slot')
print(f'named slots {sorted(NAMED)} checked; pure slot 180 -> {pure_target:#x} (in {shared} vtable entries of the collection)')

# IOService slots overridden in IOHIDFamily
overrides = [i for i in range(168) if in_text(targets[i])]
print('IOService slots IOHIDDevice overrides:', overrides)

# The metaclass, the constructor, the destructor, the instance size
meta_code = code(targets[7], 4)
require([i.mnemonic for i in meta_code] == ['bti', 'adrp', 'add', 'ret'], 'getMetaClass is adrp/add/ret')
metaclass = page_add(meta_code, 1)
ins = list(md.disasm(fam.read(text['va'], text['filesize']), text['va']))
at = {i.address: k for k, i in enumerate(ins)}
size, constructors = None, []
for k in range(len(ins) - 8):
    v = page_add(ins, k)
    # The metaclass constructor has it in x0 (this); a subclass's passes it in x2 (its superclass)
    if v == metaclass and ins[k].op_str.startswith('x0,'):
        for j in ins[k + 2:k + 8]:
            if j.mnemonic == 'mov' and j.op_str.startswith('w3, #'):
                require(size is None, 'one metaclass constructor')
                size = int(j.op_str.split('#')[1], 16)
            if j.mnemonic == 'bl':
                break
    if v == vptr - 16 and ins[k + 2].mnemonic == 'add' and ins[k + 2].op_str.endswith('#0x10'):
        start = starts[next(n for n in range(len(starts)) if starts[n] > ins[k].address) - 1]
        constructors.append(start)
require(size, 'the instance size')
# IOHIDDevice(const OSMetaClass *): calls IOService's first thing, with the x1 it was given
c2 = None
for start in sorted(set(constructors)):
    body = ins[at[start]:at[start] + 12]
    call = next((i for i in body if i.mnemonic == 'bl'), None)
    before = body[:body.index(call)] if call else []
    if call and not any(i.op_str.startswith(('x1,', 'w1,')) for i in before):
        require(c2 is None, 'one IOHIDDevice(const OSMetaClass *)')
        c2 = start
require(c2, 'the protected constructor')
service_c2 = int(next(i for i in ins[at[c2]:at[c2] + 12] if i.mnemonic == 'bl').op_str.lstrip('#'), 16)
# The class is abstract: slots 0 and 1 (D1, D0) are traps. ~IOHIDDevice (D2, which subclass destructors call) is the function
# before getMetaClass: a tail call of IOService's (through the family's stub)
require([i.mnemonic for i in code(targets[0], 2)] == ['bti', 'brk'], 'slot 0 is the abstract class\'s trap')
d2 = targets[7] - 8
d2_code = code(d2, 2)
require(d2 in starts and [i.mnemonic for i in d2_code] == ['bti', 'b'],
        'the destructor: a tail call of IOService\'s, just before getMetaClass')
print(f'metaclass {metaclass:#x}, instance size {size:#x} (24A446 {ref["instance_size"]}), C2 {c2:#x} (IOService C2 via '
      f'{service_c2:#x}), D2 {d2:#x}')

# NativeHidInput.cpp's edge wrapper: the tables it indexes by slot number
source = Path(args.driver).read_text()
block = source[source.index('kSlotDiversity[]={'):]
driver_div = [int(x, 16) for x in re.findall(r'0x[0-9a-f]{4}', block[:block.index('};')])]
require(len(driver_div) == 220 and driver_div[198] == 0x1134, 'NativeHidInput.cpp lists 220 event driver diversities')
drivers = [s for s, n in table(driver_div) if n == 220]
require(len(drivers) >= 2, f'IOHIDEventDriver and AppleUserHIDEventService with the 220 24A446 diversities ({len(drivers)} found)')
event = {18: 0x8758, 23: 0x02c5, 24: 0x130e, 25: 0xf637}
events = [s for s in fixups if data['va'] <= s < data['va'] + data['size'] and s - 8 not in fixups and
          all(s + 8 * k in fixups and fixups[s + 8 * k][3] == v for k, v in event.items())]
require(len(events) == 1 and discriminator('_ZN10IOHIDEvent7getTypeEv') == 0x8758, 'one IOHIDEvent vtable with the 24A446 slots')
print(f'edge wrapper: {len(drivers)} 220-slot event driver tables, dispatchEvent at 198; IOHIDEvent {events[0] - 16:#x}')

fixture = {
    'kernelcache_sha256': KC_SHA, 'collection_slide': '0x0', 'reference_sha256': ref['kernelcache_sha256'],
    'vtable': hex(vptr - 16), 'instance_size': hex(size), 'pure_target': hex(pure_target),
    'slots': [[hex(t), hex(fixups[vptr + 8 * i][3])] for i, t in enumerate(targets)],
    'named_slots': {str(k): v for k, v in NAMED.items()}, 'service_overrides': overrides,
    'family_text': [hex(text['va']), hex(text['va'] + text['size'])],
    'event_driver_tables': [hex(s - 16) for s in drivers], 'event_table': hex(events[0] - 16),
    'bindings': {'__ZN11IOHIDDeviceC2EPK11OSMetaClass': hex(c2), '__ZN11IOHIDDeviceD2Ev': hex(d2),
                 '__ZN11IOHIDDevice10gMetaClassE': hex(metaclass), '__ZTV11IOHIDDevice': hex(vptr - 16)}}
Path(args.out).write_text(json.dumps(fixture, indent=1) + '\n')
print('wrote', args.out)
