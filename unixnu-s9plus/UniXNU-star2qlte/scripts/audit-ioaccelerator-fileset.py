#!/usr/bin/env python3
"""Write the IOAcceleratorES base-class record of iOS 27.2.1 (24B156) that build-adreno740-accelerator.py binds to.

    audit-ioaccelerator-fileset.py [--kernelcache KC] [--out package/ioaccelerator-base-abi-24B156.json]

The reference is UniXNU's iPadOS 27 (24A446) record, scripts/data/ioaccelerator-base-abi-24A446.json: a 136-byte class of
168 IOService slots with only 0, 1 (destructors) and 7 (getMetaClass) its own. 24B156's kernelcache is stripped, so
`ipsw kernel cpp` finds the class (its metaclass, vtable and static initializer in IOGPUFamily), and every field written
here is then checked in the code:

- The static initializer constructs the metaclass with the name "IOAcceleratorES" and size 0x88 (mov w3, #0x88).
- The vtable has 168 entries; its targets equal IOService's in every slot but 0, 1 and 7, and the signing diversities
  equal IOService's in every slot.
- Slot 7 is getMetaClass: adrp/add of the metaclass, ret.
- The two constructors before the destructors (0x38 apart, as 24A446's) each call one function, IOService::IOService
  (const OSMetaClass *), then sign (DA, 0xcda1) and store this vtable's address point.
- The nondeleting destructor (just before slot 0) and slot 0 are `bti c; b IOService::~IOService`.

collection_slide is 0: a fileset keeps the kexts at their kernelcache addresses.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
UNIXNU = ROOT.parents[1] / 'UniXNU' if (ROOT.parents[1] / 'UniXNU').is_dir() else ROOT.parent
sys.path.insert(0, str(UNIXNU / 'kits/XnuPrelink'))
from kc_image import Image  # noqa: E402
import capstone  # noqa: E402

parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
parser.add_argument('--kernelcache', default=str(UNIXNU / 'out/ipsw/24B156/kernelcache.decompressed'))
parser.add_argument('--reference', default=str(UNIXNU / 'scripts/data/ioaccelerator-base-abi-24A446.json'))
parser.add_argument('--out', default=str(ROOT / 'package/ioaccelerator-base-abi-24B156.json'))
args = parser.parse_args()

def require(ok, what):
    if not ok:
        sys.exit('audit failed: ' + what)


raw = Path(args.kernelcache).read_bytes()
KC_SHA = hashlib.sha256(raw).hexdigest()
ref = json.loads(Path(args.reference).read_text())
require(ref['instance_bytes'] == 136 and ref['virtual_entries'] == 168 and ref['metadata_overrides'] == [0, 1, 7],
        'the 24A446 reference is the expected class')
im = Image(raw)
fx = im.fixups()
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
md.detail = True
MASK = (1 << 64) - 1


def cpp(name, entry):
    out = subprocess.run(['ipsw', 'kernel', 'cpp', '--json', '-e', entry, '-c', name, args.kernelcache],
                         capture_output=True, text=True, check=True, timeout=900).stdout
    found = [c for c in json.loads(out) if c['Name'] == name]
    require(len(found) == 1, f'one {name} in {entry}')
    return found[0]


def code(va, count):
    return list(md.disasm(im.read(va, count * 4), va))


def slots(vt):
    out = []
    while vt + 8 * len(out) in fx:
        out.append(fx[vt + 8 * len(out)])
    return out


def adrp_add(insns):
    """The address an adrp + add pair forms, or None."""
    if len(insns) < 2 or insns[0].mnemonic != 'adrp' or insns[1].mnemonic != 'add':
        return None
    return (insns[0].operands[1].imm + insns[1].operands[2].imm) & MASK


def target(insn):
    """A branch's target as an unsigned address (capstone gives signed immediates)."""
    return insn.operands[0].imm & MASK


accel = cpp('IOAcceleratorES', 'com.apple.iokit.IOGPUFamily')
service = cpp('IOService', 'com.apple.kernel')
require(accel['Size'] == 0x88, 'instance size 0x88')
metaclass, vtable = accel['MetaPtr'], accel['VtableAddr']

# The static initializer: the metaclass, its name and its size.
init = code(accel['Ctor'] - 0x24, 10)
require(any(i.mnemonic == 'mov' and i.op_str == 'w3, #0x88' for i in init), 'the initializer passes size 0x88')
require(adrp_add([i for i in init if i.op_str.startswith('x19') or i.op_str.startswith('x19,')][:2]) == metaclass,
        'the initializer constructs this metaclass')
name_at = adrp_add([i for i in init if i.op_str.startswith('x1,')][:2])
require(name_at is not None and im.read(name_at, 16) == b'IOAcceleratorES\0', 'the metaclass is named IOAcceleratorES')

A, S = slots(vtable), slots(service['VtableAddr'])
require(len(A) == 168 and len(S) == 168, '168 vtable entries, as IOService')
differ = [k for k in range(168) if A[k][0] != S[k][0]]
require(differ == [0, 1, 7], 'only slots 0, 1 and 7 are its own')
require(all(A[k][1:] == S[k][1:] for k in range(168)), 'the slot diversities are IOService\'s')

get_meta = A[7][0]
g = code(get_meta, 4)
require(g[0].mnemonic == 'bti' and adrp_add(g[1:3]) == metaclass and g[3].mnemonic == 'ret', 'slot 7 is getMetaClass')

slot0 = A[0][0]
d0 = code(slot0, 2)
require(d0[0].mnemonic == 'bti' and d0[1].mnemonic == 'b', 'slot 0 is a tail call')
service_dtor = target(d0[1])
nondeleting = slot0 - 8
nd = code(nondeleting, 2)
require(nd[0].mnemonic == 'bti' and nd[1].mnemonic == 'b' and target(nd[1]) == service_dtor,
        'the nondeleting destructor tail-calls IOService::~IOService')

ctors = [nondeleting - 0x70, nondeleting - 0x38]
service_ctor = None
for c in ctors:
    body = code(c, 14)
    require(body[0].mnemonic == 'bti' and body[1].mnemonic == 'pacibsp', f'{c:#x} is a function start')
    calls = [target(i) for i in body if i.mnemonic == 'bl']
    require(len(calls) == 1, f'{c:#x} makes one call')
    service_ctor = service_ctor or calls[0]
    require(calls[0] == service_ctor, 'both constructors call the same IOService constructor')
    k = next(n for n, i in enumerate(body) if i.mnemonic == 'adrp' and i.op_str.startswith('x16'))
    point = adrp_add(body[k:k + 2]) + body[k + 2].operands[2].imm
    require(point == vtable, f'{c:#x} stores this vtable\'s address point')
    require(any(i.mnemonic == 'movk' and '#0xcda1' in i.op_str for i in body) and any(i.mnemonic == 'pacda' for i in body),
            f'{c:#x} signs the vtable pointer (DA, 0xcda1)')

record = dict(
    kernelcache_sha256=KC_SHA,
    collection_slide='0x0',
    metaclass=f'{metaclass:#x}',
    instance_bytes=136,
    virtual_entries=168,
    operational_overrides=[],
    metadata_overrides=[0, 1, 7],
    protected_compatible_constructor_aliases=[f'{c:#x}' for c in ctors],
    nondeleting_destructor=f'{nondeleting:#x}',
    get_meta_class=f'{get_meta:#x}',
    evidence=(f'IOGPUFamily static initializer at {accel["Ctor"]:#x} constructs IOAcceleratorES::gMetaClass ({metaclass:#x}) with '
              f'size 0x88. vtable address point {vtable:#x} has 168 IOService entries; only slots 0, 1 (destructors {slot0:#x}, '
              f'{A[1][0]:#x}) and 7 (getMetaClass) differ from IOService\'s, and every slot keeps IOService\'s diversity. Both '
              f'constructors call {service_ctor:#x} (IOService::IOService(const OSMetaClass *)) and store the signed vtable '
              f'(DA, 0xcda1); the nondeleting destructor tail-calls {service_dtor:#x} (IOService::~IOService). Found with ipsw '
              f'kernel cpp and checked by audit-ioaccelerator-fileset.py.'))
Path(args.out).write_text(json.dumps(record, indent=2) + '\n')
print('PASS: IOAcceleratorES on 24B156:', ', '.join(f'{k} {v}' for k, v in record.items() if k not in ('evidence', 'kernelcache_sha256')))
