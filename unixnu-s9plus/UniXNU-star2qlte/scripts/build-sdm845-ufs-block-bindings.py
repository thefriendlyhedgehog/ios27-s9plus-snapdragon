#!/usr/bin/env python3
"""Bind Sdm845UfsBlock (package/Sdm845UfsProbe.cpp) to iOS's IOBlockStorageDevice, and archive the probe with the bindings.

UniXNU's scripts/build-virtio-mmio-bindings.py, for this board's class and object. Sdm845UfsBlock derives from the
IOBlockStorageDevice in iOS's IOStorageFamily kext, which isn't linked with XNU: its base constructor, destructor,
metaclass and the inherited methods that no kernel symbol names have to be bound to their addresses in the prelinked
kernel. Those come from package/sdm845-storage-audit.json, the record of scripts/audit-sdm845-storage.py for this
kernel (the kext addresses don't move when XNU changes; after a build, rerun the audit and compare). As upstream, this
checks first that the class fills all 190 vtable slots, adds none, and overrides only what IOBlockStorageDevice declares.

Runs after build-sdm845-ufs-probe.py in board.toml [kernel] archives and replaces its archive,
build/sdm845-ufs-probe/libSdm845UfsProbe.a, with the objects plus original-bindings.o.

--audit FILE takes another audit (package/sdm845-storage-audit-24B156.json, from audit-sdm845-storage-fileset.py): a fileset
audit names Apple's own IOStorageFamily addresses, which a fileset kernel keeps, and is checked against the map's kernelcache
instead of a previous kernel. With build-sdm845-ufs-probe.py --fileset, the archive is its fileset-objects.txt plus the bindings.
"""
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
import native_prelink as np
out = ROOT / 'build/sdm845-ufs-probe'
audit_name = sys.argv[sys.argv.index('--audit') + 1] if '--audit' in sys.argv else 'package/sdm845-storage-audit.json'
audit = json.loads((ROOT / 'kits/star2qlte' / Path(audit_name).name).read_text())
FILESET = audit.get('format') == 'fileset'
component = 'Sdm845UfsBlock'
mangled = str(len(component)) + component
obj_path = out / 'Sdm845UfsProbe.o'
obj = obj_path.read_bytes()
image = np.macho(obj)
if audit['method_slots'] != 190 or not audit['abstract_complete_destructors_trap']:
    raise SystemExit('First qualify original storage metadata and its real base functions')
offset = next(at for cmd, at, size in image['commands'] if cmd == 2)
sy, count, st, _ = struct.unpack_from('<4I', obj, offset + 8)
symbols = []
for i in range(count):
    ix, kind, _, _, value = struct.unpack_from('<IBBHQ', obj, sy + i * 16)
    symbols.append((obj[st + ix:obj.index(b'\0', st + ix)].decode(), value, kind))
vtable = next(v for name, v, kind in symbols if name == '__ZTV' + mangled)
relocations = {}
for segment in image['segments']:
    for section in segment['sections']:
        if section['va'] <= vtable < section['va'] + section['size']:
            ro, rc = struct.unpack_from('<II', obj, section['command_offset'] + 56)
            for i in range(rc):
                address, word = struct.unpack_from('<II', obj, ro + i * 8)
                if word >> 27 & 1 and word >> 28 == 0 and word >> 25 & 3 == 3:
                    relocations[section['va'] + address] = symbols[word & 0xffffff][0]
compiled = [relocations.get(vtable + 16 + i * 8) for i in range(190)]
if not all(compiled) or vtable + 16 + 190 * 8 in relocations or '___cxa_pure_virtual' in compiled:
    raise SystemExit('Concrete block class has missing/additional/pure virtual methods')
all_names = list(dict.fromkeys(compiled + [r['reference_name'] for r in audit['methods']]))
demangled = subprocess.check_output(['xcrun', 'c++filt'], input='\n'.join(n[1:] for n in all_names) + '\n', text=True).splitlines()
readable = dict(zip(all_names, demangled))
overrides = 0
for row, actual in zip(audit['methods'], compiled):
    expected = row['reference_name']
    own = actual.startswith(('__ZN' + mangled, '__ZNK' + mangled))
    if expected == '___cxa_pure_virtual':
        if not own:
            raise SystemExit('A required transport operation is not implemented')
    elif actual != expected:
        if not own or (row['slot'] not in (0, 1) and readable[actual].split('::', 1)[1] != readable[expected].split('::', 1)[1]):
            raise SystemExit('Concrete subclass dispatch mismatch at slot ' + str(row['slot']))
    overrides += own
# The binding values come from the recorded audit; the kernel only proves the audit's identity. It's the previous
# build's (this build's is linked after this step), so a mismatch means rerun the audit and compare, not stop.
kernel_path = ROOT.parent / 'kernel/kernel.macho'
if FILESET:
    # Apple's addresses are fixed by the kernelcache; the map says the inherited slots are still the same native methods
    map_path = ROOT.parent / 'kernel/kernel.map.json'
    if map_path.exists():
        inputs = json.loads(map_path.read_text())['inputs']
        if inputs['kernelcache_sha256'] != audit['kernelcache_sha256']:
            raise SystemExit('Sdm845UfsBlock: the audit is for another kernelcache')
        if inputs.get('native_sha256') != audit.get('map_native_sha256'):
            print('Sdm845UfsBlock: the native kernel changed since the audit; rerun audit-sdm845-storage-fileset.py and compare')
elif kernel_path.exists() and hashlib.sha256(kernel_path.read_bytes()).hexdigest() != audit['candidate_sha256']:
    print('Sdm845UfsBlock: the last kernel differs from the audit record; rerun audit-sdm845-storage.py and compare')
possible = {r['reference_name']: int(r['candidate_target'], 16) for r in audit['methods'] if not r['kernel_names']}
possible.update({'__ZN20IOBlockStorageDeviceC2EPK11OSMetaClass': int(audit['original_protected_constructor'], 16),
                 '__ZN20IOBlockStorageDeviceD2Ev': int(audit['original_base_destructor'], 16),
                 '__ZN20IOBlockStorageDevice10gMetaClassE': int(audit['original_metaclass'], 16),
                 '__ZTV20IOBlockStorageDevice': int(audit['vtable'], 16)})
undefined = [name for name, value, kind in symbols if kind == 1 and ('IOBlockStorageDevice' in name)]
unbound = [name for name in undefined if name not in possible]
if unbound:
    raise SystemExit('Unqualified original storage import: ' + ', '.join(unbound))
# Abstract D1/D0 are BRK traps. Only actual base D2 is appropriate for this subclass.
if any(re.search(r'IOBlockStorageDeviceD[01]Ev$', n) for n in undefined):
    raise SystemExit('Concrete driver must not invoke abstract complete/deleting destruction')
bindings = {name: possible[name] for name in undefined}
assembly = out / 'original-bindings.S'
# In a fileset the prelink moves each native segment on its own and repairs the references between them (split info). A
# PC-relative reference to an absolute symbol outside the image has none, so a bl to one moves with our __TEXT_EXEC
# (m4-ios27-ufs1: the bl to the constructor landed 0x2ecc000 past it, a fetch abort). Data references are plain words with
# no fixup and stay put. So in a fileset each function is a trampoline in our text that builds the address and branches
# (movz/movk x16, br x16: no literal, nothing to relocate); the metaclass and the vtable, which only data names, stay absolute.
data_only = {'__ZN20IOBlockStorageDevice10gMetaClassE', '__ZTV20IOBlockStorageDevice'}


def trampoline(name, value):
    moves = ''.join(f'  {"movz" if i == 0 else "movk"} x16, #{value >> (16 * i) & 0xffff:#x}, lsl #{16 * i}\n'
                    for i in range(4))
    return f'.globl {name}\n.p2align 2\n{name}:\n{moves}  br x16\n'


if FILESET:
    assembly.write_text('.text\n' + ''.join(trampoline(name, value) for name, value in sorted(bindings.items())
                                            if name not in data_only) +
                        ''.join(f'.globl {name}\n.set {name}, {value:#x}\n' for name, value in sorted(bindings.items())
                                if name in data_only))
else:
    assembly.write_text(''.join(f'.globl {name}\n.set {name}, {value:#x}\n' for name, value in sorted(bindings.items())))
subprocess.run(['xcrun', 'clang', '-target', 'arm64-apple-ios17.0', '-Werror', '-Wno-incompatible-sysroot',
                '-c', assembly, '-o', out / 'original-bindings.o'], check=True)
archive = out / 'libSdm845UfsProbe.a'
archive.unlink(missing_ok=True)
# G3: the Adreno740 closure build-sdm845-ufs-probe.py chose
adreno_objects = (out / 'adreno-objects.txt').read_text().split() if (out / 'adreno-objects.txt').exists() else []
# USB stages 2-3: Sdm845Dwc3 and its AppleUSBXDCI bindings (build-sdm845-ufs-probe.py)
adreno_objects += (out / 'usb-objects.txt').read_text().split() if (out / 'usb-objects.txt').exists() else []
if FILESET:
    members = (out / 'fileset-objects.txt').read_text().split()
else:
    members = [str(p) for p in (obj_path, out / 'Sdm845TouchProbe.o', out / 'Sdm845GpuProbe.o', out / 'Sdm845UsbProbe.o',
               out / 'Sdm845Buttons.o', out / 'Sdm845Thermal.o', out / 'Sdm845Battery.o', out / 'Sdm845Wifi.o',
               out / 'gmu-firmware.o')] + adreno_objects
subprocess.run(['xcrun', 'ar', 'rcs', archive, *members, out / 'original-bindings.o'], check=True)
(out / 'bindings.json').write_text(json.dumps(dict(original_candidate_sha256=audit['candidate_sha256'],
    compiled_object_sha256=hashlib.sha256(obj).hexdigest(), virtual_methods_checked=190,
    concrete_overrides=overrides, bindings={name: hex(value) for name, value in bindings.items()}), indent=2) + '\n')
print(f'Sdm845UfsBlock: 190 slots, {overrides} overrides, {len(bindings)} storage imports bound; {archive}')
