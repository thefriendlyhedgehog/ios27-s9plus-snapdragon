#!/usr/bin/env python3
"""Bind UniXNU's SoftwareAES (class NativeAES) to iOS 27's own IOAESAccelerator, in a fileset kernel.

    build-software-aes-fileset.py --audit software-aes-audit-24B156.json

Runs after component:SoftwareAES in board.toml's 24B156 archives and replaces its archive, build/software-aes/libSoftwareAES.a,
with NativeAES.o plus the bindings; star2qlte-ios27_defconfig force-loads it (CONFIG_XNU_EXTRA_LD_ARCHIVES) and
patches/xnu-12377/s9-ufs-probe-personality.patch gives NativeAES its personality (IOResources, once IOBSD is up).

UniXNU's own path (scripts/build-software-aes-bindings.py, CONFIG_XNU_NATIVE_AES) is the 21H461 native prelink's, with the
prelinked crypto bootstrap; this kernel is a fileset with the source one. Here, as build-sdm845-ufs-block-bindings.py does for
Sdm845UfsBlock: the values come from the recorded audit (package/software-aes-audit-24B156.json, from
audit-software-aes-fileset.py on the kernelcache, this kernel's map and NativeAES.o), each function is a trampoline in our text
(movz/movk x16, br x16: a fileset moves our __TEXT_EXEC on its own, and a bl to an absolute symbol would move with it), and the
metaclass, which only data names, stays absolute.

The checks: the compiled class has the audit's 181 slots with the same names (the audit's object was compiled with
NATIVE_AES_DARWIN26; slot 168, getAlgorithmName, is NativeAES's own either way), and its IOAESAccelerator imports are exactly the
audit's 8 inherited methods, the protected constructor, the base destructor and the metaclass.
"""
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
import native_prelink as np  # noqa: E402

audit_name = sys.argv[sys.argv.index('--audit') + 1] if '--audit' in sys.argv else 'software-aes-audit-24B156.json'
audit = json.loads((ROOT / 'kits/star2qlte' / Path(audit_name).name).read_text())
if audit.get('format') != 'fileset' or audit.get('class_name') != 'IOAESAccelerator' or audit['method_slots'] != 181:
    raise SystemExit('SoftwareAES: not a fileset IOAESAccelerator audit')
out = ROOT / 'build/software-aes'
obj_path = out / 'NativeAES.o'
obj = obj_path.read_bytes()
image = np.macho(obj)
offset = next(at for cmd, at, size in image['commands'] if cmd == 2)
sy, count, st, _ = struct.unpack_from('<4I', obj, offset + 8)
symbols = []
for i in range(count):
    ix, kind, _, _, value = struct.unpack_from('<IBBHQ', obj, sy + i * 16)
    symbols.append((obj[st + ix:obj.index(b'\0', st + ix)].decode(), value, kind))
vtable = next(v for name, v, kind in symbols if name == '__ZTV9NativeAES')
relocations = {}
for segment in image['segments']:
    for section in segment['sections']:
        if section['va'] <= vtable < section['va'] + section['size']:
            ro, rc = struct.unpack_from('<II', obj, section['command_offset'] + 56)
            for i in range(rc):
                address, word = struct.unpack_from('<II', obj, ro + i * 8)
                if word >> 27 & 1 and word >> 28 == 0 and word >> 25 & 3 == 3:
                    relocations[section['va'] + address] = symbols[word & 0xffffff][0]
compiled = [relocations.get(vtable + 16 + i * 8) for i in range(181)]
if not all(compiled) or vtable + 16 + 181 * 8 in relocations:
    raise SystemExit('SoftwareAES: NativeAES does not have 181 dispatch slots')
for row, actual in zip(audit['methods'], compiled):
    if actual != row['reference_name']:
        raise SystemExit(f'SoftwareAES: slot {row["slot"]} is {actual}, the audit has {row["reference_name"]}')
map_path = ROOT.parent / 'kernel/kernel.map.json'
if map_path.exists():
    inputs = json.loads(map_path.read_text())['inputs']
    if inputs['kernelcache_sha256'] != audit['kernelcache_sha256']:
        raise SystemExit('SoftwareAES: the audit is for another kernelcache')
    if inputs.get('native_sha256') != audit.get('map_native_sha256'):
        print('SoftwareAES: the native kernel changed since the audit; rerun audit-software-aes-fileset.py and compare')
possible = {r['reference_name']: int(r['candidate_target'], 16) for r in audit['methods']
            if r['reference_name'].startswith(('__ZN16IOAESAccelerator', '__ZNK16IOAESAccelerator'))}
possible.update({'__ZN16IOAESAcceleratorC2EPK11OSMetaClass': int(audit['original_protected_constructor'], 16),
                 '__ZN16IOAESAcceleratorD2Ev': int(audit['original_base_destructor'], 16),
                 '__ZN16IOAESAccelerator10gMetaClassE': int(audit['original_metaclass'], 16)})
undefined = sorted(name for name, value, kind in symbols if kind == 1 and ('IOAESAccelerator' in name or 'IOCryptoAccelerator' in name))
if set(undefined) != set(possible):
    raise SystemExit('SoftwareAES: imports differ from the audit: ' + ' '.join(sorted(set(undefined) ^ set(possible))))
data_only = {'__ZN16IOAESAccelerator10gMetaClassE'}


def trampoline(name, value):
    moves = ''.join(f'  {"movz" if i == 0 else "movk"} x16, #{value >> (16 * i) & 0xffff:#x}, lsl #{16 * i}\n'
                    for i in range(4))
    return f'.globl {name}\n.p2align 2\n{name}:\n{moves}  br x16\n'


assembly = out / 'original-bindings.S'
assembly.write_text('.text\n' + ''.join(trampoline(n, possible[n]) for n in undefined if n not in data_only) +
                    ''.join(f'.globl {n}\n.set {n}, {possible[n]:#x}\n' for n in undefined if n in data_only))
subprocess.run(['xcrun', 'clang', '-target', 'arm64-apple-ios17.0', '-Werror', '-Wno-incompatible-sysroot',
                '-c', assembly, '-o', out / 'original-bindings.o'], check=True)
archive = out / 'libSoftwareAES.a'
archive.unlink(missing_ok=True)
subprocess.run(['xcrun', 'ar', 'rcs', archive, obj_path, out / 'original-bindings.o'], check=True)
(out / 'bindings.json').write_text(json.dumps(dict(kernelcache_sha256=audit['kernelcache_sha256'],
    compiled_object_sha256=hashlib.sha256(obj).hexdigest(), virtual_methods_checked=181,
    bindings={n: hex(possible[n]) for n in undefined}), indent=2) + '\n')
print(f'SoftwareAES: 181 slots checked, {len(undefined)} IOAESAccelerator imports bound; {archive}')
