#!/usr/bin/env python3
"""iOS's IOAESAccelerator in a fileset kernelcache (iOS 27, 24B156), for build-software-aes-fileset.py.

    audit-software-aes-fileset.py KERNELCACHE KERNEL_MAP NATIVEAES_OBJ OUT_JSON

UniXNU's SoftwareAES (drivers/SoftwareAES, class NativeAES) derives from the IOAESAccelerator of iOS's
IOCryptoAcceleratorFamily kext. Its 21H461 bindings (UniXNU's scripts/audit-aes-interface.py and
build-software-aes-bindings.py) name a native prelink's slid addresses; in a fileset every original kext keeps Apple's
addresses, so this reads Apple's kernelcache, as audit-sdm845-storage-fileset.py does for IOBlockStorageDevice.

Why it's needed on 24B156: AppleImage4's IOService start ("finalize") waits with no timeout for an IOAESAccelerator
(waitForMatchingService) before it opens the gate that its sysctls wait on; with none, launchd's first AppleImage4 sysctl
blocks for good (m4-ios27-root11: libignition, lck_mtx_gate_wait from AppleImage4 0xfffffff008bd1568).

The checks:
  - NATIVEAES_OBJ (build/software-aes/NativeAES.o, compiled against this kernel) has 181 dispatch slots: IOService's 168,
    getAlgorithmName, IOAESAccelerator's 12; IOAESAccelerator's last 8 it inherits, the rest are the kernel's or its own;
  - exactly one 181-slot table in IOCryptoAcceleratorFamily's __DATA_CONST has, at every slot NativeAES inherits from the
    kernel, an original kernel function the map pairs with that same native symbol, and family text at all the others;
  - slot 7 (getMetaClass) is adrp/add/ret of the metaclass, whose constructor registers "IOAESAccelerator", 0x120 bytes;
  - the protected constructor (bl IOCryptoAccelerator::IOCryptoAccelerator(const OSMetaClass *), then vtable + 16 signed
    with pacda and stored) is one of two identical forms, and the base destructor D2 is the bti'd tail call 8 bytes before
    the complete destructor D1 (slot 0), to the same target.

Run from the staged tree (it reads kits/XnuPrelink).
"""
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path.cwd()
sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
from kc_image import Image  # noqa: E402
import native_prelink as np  # noqa: E402

if len(sys.argv) != 5:
    raise SystemExit(__doc__)
cache_path, map_path, obj_path, result_path = (Path(a) for a in sys.argv[1:])
SLOTS, KERNEL_SLOTS = 181, 168


def require(value, message):
    if not value:
        raise SystemExit('audit: ' + message)


# The compiled subclass
obj = obj_path.read_bytes()
om = np.macho(obj)
sycmd = next(at for cmd, at, _ in om['commands'] if cmd == 2)
symoff, count, stroff, _ = struct.unpack_from('<4I', obj, sycmd + 8)
symbols = []
for i in range(count):
    ix, kind, _, _, value = struct.unpack_from('<IBBHQ', obj, symoff + i * 16)
    symbols.append((obj[stroff + ix:obj.index(b'\0', stroff + ix)].decode(), value, kind))
vt_own = next(v for n, v, k in symbols if n == '__ZTV9NativeAES')
relocations = {}
for segment in om['segments']:
    for section in segment['sections']:
        if section['va'] <= vt_own < section['va'] + section['size']:
            ro, rc = struct.unpack_from('<II', obj, section['command_offset'] + 56)
            for i in range(rc):
                address, word = struct.unpack_from('<II', obj, ro + i * 8)
                if word >> 27 & 1 and word >> 28 == 0 and word >> 25 & 3 == 3:
                    relocations[section['va'] + address] = symbols[word & 0xffffff][0]
methods = []
for at in range(vt_own + 16, vt_own + 16 + 400 * 8, 8):
    if at not in relocations:
        break
    methods.append(relocations[at])
require(len(methods) == SLOTS, f'NativeAES has {len(methods)} dispatch slots, not {SLOTS}')
own = lambda n: n.startswith(('__ZN9NativeAES', '__ZNK9NativeAES'))  # noqa: E731
inherited = lambda n: n.startswith(('__ZN16IOAESAccelerator', '__ZNK16IOAESAccelerator'))  # noqa: E731
require(all(own(n) or inherited(n) for n in methods[KERNEL_SLOTS:]), 'a slot past IOService is not IOAESAccelerator\'s')
require(not any(inherited(n) for n in methods[:KERNEL_SLOTS]), 'IOAESAccelerator names an IOService slot')
require('___cxa_pure_virtual' not in methods, 'NativeAES leaves a pure virtual slot')

# The original side
raw = cache_path.read_bytes()
cache_sha = hashlib.sha256(raw).hexdigest()
mapping = json.loads(map_path.read_text())
require(mapping['inputs']['kernelcache_sha256'] == cache_sha, 'the map is for another kernelcache')
paired = {int(k, 16): v['name'] for k, v in mapping['functions'].items()}
cache = Image(raw)
fixups = cache.fixups()
family = Image(raw, cache.entries['com.apple.iokit.IOCryptoAcceleratorFamily'][1])
text = [(s['va'], s['va'] + s['size']) for s in family.sections if s['segment'] == '__TEXT_EXEC' and s['name'] == '__text']
in_text = lambda a: any(lo <= a < hi for lo, hi in text)  # noqa: E731
const = [s for s in family.sections if s['segment'] == '__DATA_CONST' and s['name'] == '__const']
require(len(const) == 1, 'IOCryptoAcceleratorFamily has no single __DATA_CONST,__const')
lo, hi = const[0]['va'], const[0]['va'] + const[0]['size']
found = []
for table in range(lo, hi - (SLOTS + 2) * 8 + 1, 8):
    if cache.read(table, 16) != bytes(16) or table + 16 not in fixups:
        continue
    slots = [fixups.get(table + 16 + i * 8, (None,))[0] for i in range(SLOTS)]
    if None in slots or table + 16 + SLOTS * 8 in fixups:
        continue
    ok = True
    for i, (want, got) in enumerate(zip(methods, slots)):
        if i < KERNEL_SLOTS and not own(want):
            ok = paired.get(got) == want
        else:
            # NativeAES's own and IOAESAccelerator's: Apple's family code (an own slot may also be the kernel's, unoverridden)
            ok = in_text(got) or (i < KERNEL_SLOTS and got in paired)
        if not ok:
            break
    if ok:
        found.append((table, slots))
require(len(found) == 1, f'{len(found)} tables fit the class, not one')
table, slots = found[0]


def words(at, n):
    return list(struct.unpack(f'<{n}I', cache.read(at, 4 * n)))


def page(at, word):
    imm = ((word >> 5 & 0x7ffff) << 2) | (word >> 29 & 3)
    imm -= (1 << 21) if imm & (1 << 20) else 0
    return (at & ~0xfff) + (imm << 12)


def branch(at, word):
    imm = word & 0x3ffffff
    imm -= (1 << 26) if imm & (1 << 25) else 0
    return at + imm * 4


BTI_C, PACIBSP = 0xd503245f, 0xd503237f
# getMetaClass: bti c; adrp x0; add x0; ret
w = words(slots[7], 4)
require(w[0] == BTI_C and w[1] & 0x9f00001f == 0x90000000 and w[2] & 0xffc003ff == 0x91000000 and w[3] == 0xd65f03c0,
        'getMetaClass is not bti/adrp/add/ret')
metaclass = page(slots[7] + 4, w[1]) + (w[2] >> 10 & 0xfff)

# The metaclass constructor: adrp/add x1 = "IOAESAccelerator", adrp/add x2 = the parent's metaclass, mov w3, #0x120,
# bl OSMetaClass::OSMetaClass; it is the family function that names the class string
cstr = [s for s in family.sections if s['segment'] == '__TEXT' and s['name'] == '__cstring'][0]
blob = b'\0' + cache.read(cstr['va'], cstr['size'])   # it may be the section's first string
at = blob.find(b'\0IOAESAccelerator\0')
require(at >= 0, 'no "IOAESAccelerator" class name string')
name_va = cstr['va'] + at
meta_ctor = []
for lo_t, hi_t in text:
    for at in range(lo_t, hi_t - 32, 4):
        w = words(at, 7)
        if (w[0] & 0x9f00001f == 0x90000001 and w[1] & 0xffc003ff == 0x91000021 and
                page(at, w[0]) + (w[1] >> 10 & 0xfff) == name_va and w[2] & 0x9f00001f == 0x90000002 and
                w[4] == 0x52802403):   # mov w3, #0x120
            meta_ctor.append((at, page(at + 8, w[2]) + (w[3] >> 10 & 0xfff)))
# Its emitted forms (the constructor and its inlined copies) all name one parent metaclass, IOCryptoAccelerator's
require(meta_ctor and len({parent for _, parent in meta_ctor}) == 1,
        f'{len(meta_ctor)} metaclass constructors name IOAESAccelerator with 0x120 bytes, not with one parent')
parent_metaclass = meta_ctor[0][1]
meta_ctor = [at for at, _ in meta_ctor]

# The protected constructors: bti c; pacibsp; stp; mov x29, sp; bl P; adrp x16; add x16; add x16, #16; mov x17, x0;
# movk x17, #0xcda1, lsl 48; pacda x16, x17; str x16, [x0]
constructors, parents = [], set()
for lo_t, hi_t in text:
    for at in range(lo_t, hi_t - 48, 4):
        w = words(at, 12)
        if w[0:4] != [BTI_C, PACIBSP, 0xa9bf7bfd, 0x910003fd] or w[4] >> 26 != 0b100101:
            continue
        if not (w[5] & 0x9f00001f == 0x90000010 and w[6] & 0xffc003ff == 0x91000210 and w[7] == 0x91004210):
            continue
        if page(at + 20, w[5]) + (w[6] >> 10 & 0xfff) != table or w[8:11] != [0xaa0003f1, 0xf2f9b431, 0xdac10a30] or \
                w[11] != 0xf9000010:
            continue
        constructors.append(at)
        parents.add(branch(at + 16, w[4]))
require(len(constructors) == 2 and len(parents) == 1, f'{len(constructors)} protected constructors, not two identical ones')
parent_ctor = parents.pop()
require(in_text(parent_ctor), 'the protected constructors do not call a family constructor (IOCryptoAccelerator)')
constructor = constructors[0]

# D1 (slot 0) and D2 just before it: bti c; b T, both to the same target in family text
d1 = slots[0]
w1, w2 = words(d1, 2), words(d1 - 8, 2)
require(w1[0] == BTI_C and w2[0] == BTI_C and w1[1] >> 26 == 0b000101 and w2[1] >> 26 == 0b000101 and
        branch(d1 + 4, w1[1]) == branch(d1 - 4, w2[1]) and in_text(branch(d1 + 4, w1[1])),
        'the base destructor is not the tail call before D1, to the same family destructor')
destructor = d1 - 8

methods_out = []
for i, (name, target) in enumerate(zip(methods, slots)):
    kernel = [name] if i < KERNEL_SLOTS and not own(name) else []
    methods_out.append(dict(slot=i, reference_name=name, candidate_target=hex(target), kernel_names=kernel))
result = dict(format='fileset', class_name='IOAESAccelerator', public_source='drivers/SoftwareAES/OriginalAESABI.h',
              kernelcache_sha256=cache_sha, map_native_sha256=mapping['inputs'].get('native_sha256'),
              compiled_object_sha256=hashlib.sha256(obj).hexdigest(), method_slots=SLOTS,
              kernel_bindings=sum(1 for m in methods_out if m['kernel_names']),
              owned_methods=sum(1 for n in methods if own(n)), inherited_family_methods=sum(1 for n in methods if inherited(n)),
              vtable=hex(table), original_metaclass=hex(metaclass), original_metaclass_constructors=[hex(a) for a in meta_ctor],
              original_parent_metaclass=hex(parent_metaclass),
              original_protected_constructor=hex(constructor), original_protected_constructor_forms=[hex(c) for c in constructors],
              original_parent_constructor=hex(parent_ctor), original_base_destructor=hex(destructor),
              instance_size=0x120, methods=methods_out)
result_path.write_text(json.dumps(result, indent=2) + '\n')
print(f'PASS: vtable {table:#x}, metaclass {metaclass:#x}, constructor {constructor:#x}, base destructor {destructor:#x}; '
      f'{SLOTS} slots: {result["owned_methods"]} owned, {result["inherited_family_methods"]} from the family, '
      f'{result["kernel_bindings"]} from the kernel, each paired by the map')
