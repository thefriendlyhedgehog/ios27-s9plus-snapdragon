#!/usr/bin/env python3
"""iOS's IOBlockStorageDevice in a fileset kernelcache (iOS 27, 24B156), for build-sdm845-ufs-block-bindings.py.

    audit-sdm845-storage-fileset.py KERNELCACHE KERNEL_MAP OUT_JSON

audit-sdm845-storage.py is the 21H461 version: that board kernel is a native prelink, in which the kexts are slid and
the audit reads their tables in our kernel.macho. In a fileset (XnuPrelink's fileset path) every original kext keeps
Apple's addresses, so this reads Apple's kernelcache itself and uses the matcher's map (kernel/kernel.map.json) to say
which native kernel function each kernel-side vtable slot became. Its checks are the old ones:

  - the public class, compiled against this kernel's headers from the profile's IOStorageFamily (refer/IOStorageFamily),
    is 0x90 bytes with 190 dispatch slots, 14 of them pure virtual;
  - exactly one 190-slot table in IOStorageFamily's __DATA_CONST has, at every slot the reference fills from the kernel,
    an original kernel function that the map pairs with that same native symbol, and IOStorageFamily text at the others;
  - slot 7 (getMetaClass) is adrp/add/ret of the metaclass; slots 0 and 1 (the complete destructors) are brk traps;
  - the protected constructor (ordinary or PAC form: bl IOService::IOService(const OSMetaClass *), then the vtable + 16
    stored into the object, signed with pacda when the class is arm64e) is the only one that stores this vtable, and
    the base destructor is a tail call to IOService::~IOService.

Run from the staged tree (it needs build/xnu/ios-obj's compile records and refer/IOStorageFamily).
"""
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

ROOT = Path.cwd()
sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
from kc_image import Image  # noqa: E402

if len(sys.argv) != 4:
    raise SystemExit(__doc__)
cache_path, map_path, result_path = (Path(a) for a in sys.argv[1:])


def require(value, message):
    if not value:
        raise SystemExit('audit: ' + message)


# The reference object: the public class compiled against this kernel (as audit-sdm845-storage.py does)
source = ROOT / 'refer/IOStorageFamily'
revision = subprocess.check_output(['git', '-C', source, 'rev-parse', 'HEAD'], text=True).strip()
out = ROOT / 'build/sdm845-storage-fileset'
headers = out / 'include/IOKit/storage'
headers.mkdir(parents=True, exist_ok=True)
for path in source.glob('*.h'):
    shutil.copyfile(path, headers / path.name)
sdk = Path(subprocess.check_output(['xcrun', '--sdk', 'macosx', '--show-sdk-path'], text=True).strip())
shutil.copyfile(sdk / 'usr/include/TargetConditionals.h', out / 'include/TargetConditionals.h')
record = json.loads((ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/IOPlatformExpert.cpo.json')
                    .read_text().strip().rstrip(','))
obj_path = out / 'IOBlockStorageDevice-reference.o'
arguments, command, index = record['arguments'], [], 0
while index < len(arguments):
    value = arguments[index]
    if value == record['file']:
        command.append(str(source / 'IOBlockStorageDevice.cpp'))
    elif value == '-o':
        command += ['-o', str(obj_path)]
        index += 1
    elif value in ('-MF', '-MJ'):
        index += 1
    elif value == '-Xclang' and arguments[index + 1].startswith('-W'):
        index += 1
    elif not value.startswith('-W') and value not in ('-MD', '-MP'):
        command.append(value)
    index += 1
command += ['-I', str(out / 'include'), '-I', str(ROOT / '.cache/xnu-work/osfmk'), '-w']
r = subprocess.run(command, cwd=record['directory'], capture_output=True, text=True)
(out / 'compile.log').write_text(r.stdout + r.stderr)
require(r.returncode == 0, 'the reference object did not compile:\n' + (r.stdout + r.stderr)[-3000:])
obj = obj_path.read_bytes()
sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
import native_prelink as np  # noqa: E402
om = np.macho(obj)
dwarf = subprocess.check_output(['xcrun', 'dwarfdump', '--name=IOBlockStorageDevice', '--show-children', obj_path], text=True)
size = re.search(r'DW_AT_name\s+\("IOBlockStorageDevice"\)[\s\S]{0,200}?DW_AT_byte_size\s+\((0x[0-9a-f]+)\)', dwarf)
require(size and int(size[1], 16) == 0x90, 'the public class is no longer 0x90 bytes')
sycmd = next(at for cmd, at, _ in om['commands'] if cmd == 2)
symoff, count, stroff, _ = struct.unpack_from('<4I', obj, sycmd + 8)
symbols = []
for i in range(count):
    ix, kind, _, _, value = struct.unpack_from('<IBBHQ', obj, symoff + i * 16)
    symbols.append(dict(name=obj[stroff + ix:obj.index(b'\0', stroff + ix)].decode(), value=value, kind=kind))
vt_ref = next(s['value'] for s in symbols if s['name'] == '__ZTV20IOBlockStorageDevice')
relocations = {}
for segment in om['segments']:
    for section in segment['sections']:
        if section['va'] <= vt_ref < section['va'] + section['size']:
            ro, rc = struct.unpack_from('<II', obj, section['command_offset'] + 56)
            for i in range(rc):
                address, word = struct.unpack_from('<II', obj, ro + i * 8)
                if word >> 27 & 1 and word >> 28 == 0 and word >> 25 & 3 == 3:
                    relocations[section['va'] + address] = symbols[word & 0xffffff]['name']
methods = []
for at in range(vt_ref + 16, vt_ref + 16 + 400 * 8, 8):
    if at not in relocations:
        break
    methods.append(relocations[at])
require(len(methods) == 190 and methods.count('___cxa_pure_virtual') == 14,
        f'the public dispatch shape changed: {len(methods)} slots, {methods.count("___cxa_pure_virtual")} pure virtual')
own_prefix = ('__ZN20IOBlockStorageDevice', '__ZNK20IOBlockStorageDevice')

# The original side
raw = cache_path.read_bytes()
cache_sha = hashlib.sha256(raw).hexdigest()
mapping = json.loads(map_path.read_text())
require(mapping['inputs']['kernelcache_sha256'] == cache_sha, 'the map is for another kernelcache')
paired = {int(k, 16): v['name'] for k, v in mapping['functions'].items()}
cache = Image(raw)
fixups = cache.fixups()
family = Image(raw, cache.entries['com.apple.iokit.IOStorageFamily'][1])
kernel = Image(raw, cache.entries['com.apple.kernel'][1])
text = [(s['va'], s['va'] + s['size']) for s in family.sections if s['segment'] == '__TEXT_EXEC']
const = [s for s in family.sections if s['segment'] == '__DATA_CONST' and s['name'] == '__const']
require(len(const) == 1, 'IOStorageFamily has no single __DATA_CONST,__const')
in_text = lambda a: any(lo <= a < hi for lo, hi in text)  # noqa: E731
in_kernel = lambda a: any(s['va'] <= a < s['va'] + s['size'] for s in kernel.sections)  # noqa: E731


def name_of(symbol):
    """The native kernel's name for an original target, as the reference names it (pure virtual has no pair)."""
    return paired.get(symbol)


found = []
lo, hi = const[0]['va'], const[0]['va'] + const[0]['size']
for table in range(lo, hi - (190 + 2) * 8 + 1, 8):
    if cache.read(table, 16) != bytes(16) or table + 16 not in fixups:
        continue
    slots = [fixups.get(table + 16 + i * 8, (None,))[0] for i in range(190)]
    if None in slots:
        continue
    good = True
    for want, got in zip(methods, slots):
        if want.startswith(own_prefix):
            good = in_text(got)
        elif want == '___cxa_pure_virtual':
            good = in_kernel(got)
        else:
            good = name_of(got) == want
        if not good:
            break
    if good:
        found.append((table, slots))
require(len(found) == 1, f'{len(found)} tables fit the class, not one')
table, slots = found[0]
for i in (0, 1):
    require(cache.read(slots[i] + (4 if cache.read(slots[i], 4) == struct.pack('<I', 0xd503245f) else 0), 4) ==
            struct.pack('<I', 0xd4200020), 'the complete destructors are not brk traps')
pure = {slots[i] for i, m in enumerate(methods) if m == '___cxa_pure_virtual'}
require(len(pure) == 1, 'the pure virtual slots do not share one handler')


def body(at, n):
    words = list(struct.unpack(f'<{n}I', cache.read(at, 4 * n)))
    if words[0] in (0xd503245f, 0xd503241f, 0xd503249f):   # bti c / bti / bti jc
        at += 4
        words = words[1:] + list(struct.unpack('<I', cache.read(at + 4 * (n - 1), 4)))
    return at, words


def page(at, word):
    imm = ((word >> 5 & 0x7ffff) << 2) | (word >> 29 & 3)
    imm -= (1 << 21) if imm & (1 << 20) else 0
    return (at & ~0xfff) + (imm << 12)


def stub_target(at):
    """A kext's import stub (adrp x16|x17, add/ldr, ..., br/braa) -> the GOT slot's original target."""
    w = struct.unpack('<4I', cache.read(at, 16))
    if w[0] & 0x9f00001e != 0x90000010:
        return None
    base = page(at, w[0])
    if w[1] & 0xffc00000 == 0x91000000:                    # add x17, x17, off; ldr x16, [x17]
        slot = base + (w[1] >> 10 & 0xfff)
    elif w[1] & 0xffc00000 == 0xf9400000:                  # ldr x16, [x16, off]
        slot = base + (w[1] >> 10 & 0xfff) * 8
    else:
        return None
    return fixups.get(slot, (None,))[0]


def branch(at, word):
    imm = word & 0x3ffffff
    imm -= (1 << 26) if imm & (1 << 25) else 0
    return at + imm * 4


getter, w = body(slots[7], 3)
require(w[0] & 0x9f00001f == 0x90000000 and w[1] & 0xffc003ff == 0x91000000 and w[2] in (0xd65f03c0, 0xd65f0fff),
        'getMetaClass is not adrp/add/ret')
metaclass = page(getter, w[0]) + (w[1] >> 10 & 0xfff)

constructors, destructors = [], []
for lo_t, hi_t in text:
    for at in range(lo_t, hi_t - 0x40, 4):
        w = list(struct.unpack('<16I', cache.read(at, 64)))
        # pacibsp? ; stp x29, x30, [sp, #-16]! ; mov x29, sp ; bl IOService::IOService ; adrp x16|x8 ; add ; add #16 ;
        # (mov x17, x0 ; movk x17, #disc, lsl 48 ; pacda x16, x17 ;) str xN, [x0]
        k = 1 if w[0] in (0xd503237f, 0xd503233f) else 0   # pacibsp, paciasp
        if k == 0 and struct.unpack('<I', cache.read(at - 4, 4))[0] in (0xd503237f, 0xd503233f):
            continue   # the same function, matched from its pacibsp
        if w[k:k + 2] != [0xa9bf7bfd, 0x910003fd] or w[k + 2] >> 26 != 0b100101:
            continue
        callee = stub_target(branch(at + 4 * (k + 2), w[k + 2]))
        if name_of(callee) != '__ZN9IOServiceC2EPK11OSMetaClass':
            continue
        j = k + 3
        if w[j] & 0x9f000000 != 0x90000000 or w[j + 1] & 0xff000000 != 0x91000000:
            continue
        reg = w[j] & 31
        stored = page(at + 4 * j, w[j]) + (w[j + 1] >> 10 & 0xfff)
        if w[j + 2] & 0xffc003e0 == 0x91000000 | reg << 5:     # add xR, xR, #16
            stored += w[j + 2] >> 10 & 0xfff
        if stored == table + 16:   # the entry is the bti c before it, when there is one
            constructors.append(at - 4 if struct.unpack('<I', cache.read(at - 4, 4))[0] == 0xd503245f else at)
require(len(constructors) == 1, f'{len(constructors)} constructors store this vtable, not one: ' + ' '.join(hex(c) for c in constructors))
constructor = constructors[0]
# The base destructor: the bti'd tail call right after the constructor, as in 21H461 (ctor, then D2 = b IOService::~IOService)
after = constructor
while after < constructor + 0x40:
    word = struct.unpack('<I', cache.read(after, 4))[0]
    after += 4
    if word in (0xd65f0fff, 0xd65f03c0):
        break
at, w = body(after, 1)
require(w[0] >> 26 == 0b000101 and name_of(stub_target(branch(at, w[0]))) == '__ZN9IOServiceD2Ev',
        'the base destructor after the constructor is not a tail call to IOService::~IOService')
destructor = after

methods_out = []
for i, (name, target) in enumerate(zip(methods, slots)):
    native = None if name.startswith(own_prefix) or name == '___cxa_pure_virtual' else name
    methods_out.append(dict(slot=i, reference_name=name, candidate_target=hex(target),
                            kernel_names=[native] if native else [] if name != '___cxa_pure_virtual' else ['___cxa_pure_virtual']))
owned = sum(1 for m in methods if m.startswith(own_prefix))
result = dict(format='fileset', public_source=f'IOStorageFamily {revision}',
              source_sha256=hashlib.sha256((source / 'IOBlockStorageDevice.cpp').read_bytes()).hexdigest(),
              reference_object_sha256=hashlib.sha256(obj).hexdigest(), reference_object_executed_or_linked=False,
              kernelcache_sha256=cache_sha, map_native_sha256=mapping['inputs'].get('native_sha256'),
              candidate_sha256=None, method_slots=190, kernel_bindings=190 - owned, pure_virtual_slots=14,
              inherited_kernel_methods=190 - owned - 14, owned_methods=owned,
              vtable=hex(table), original_metaclass=hex(metaclass), original_protected_constructor=hex(constructor),
              original_base_destructor=hex(destructor), abstract_complete_destructors_trap=True,
              compiled_public_class_size=0x90, methods=methods_out,
              live_instance_sizes='checked on the phone by Sdm845UfsProbe')
result_path.write_text(json.dumps(result, indent=2) + '\n')
print(f'PASS: vtable {table:#x}, metaclass {metaclass:#x}, constructor {constructor:#x}, base destructor {destructor:#x}; '
      f'190 slots: {owned} owned, 14 pure virtual, {190 - owned - 14} inherited from the kernel, each paired by the map')
