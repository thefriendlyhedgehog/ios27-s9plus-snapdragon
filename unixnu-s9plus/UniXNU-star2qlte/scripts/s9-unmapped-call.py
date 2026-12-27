#!/usr/bin/env python3
"""Name the kernel function behind a "fileset: original component called an unmapped kernel function from PC" panic.

    s9-unmapped-call.py PC [KERNEL] [KERNELCACHE]

The panic's PC is the return address of a call from an original kext into _unixnu_fileset_unmapped (XnuPrelink's stub for
a kernel function its matcher didn't pair). Kexts keep their original addresses in the emitted fileset, so the call at PC-4
in Apple's kernelcache names the original target. This prints the kext, the original target, the functions the matcher
did pair around it (by address in Apple's kernel and by name in ours), and how many kexts call it, which is what a
reviewed record (profiles/os/<os>/fileset-<build>-symbols.json, scripts/s9-prelink-plain.py) needs.
"""
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / 'UniXNU/out/star2qlte/ios-27.2.1-24B156/star2qlte-ios27'
sys.path.insert(0, str(ROOT / 'UniXNU/kits/XnuPrelink'))
from kc_image import Image  # noqa: E402


def follow(image, at):
    """Final target of a bl at `at`, through adrp/add/br-style stubs (auth stubs: adrp, add, ldr, braa)."""
    word = struct.unpack('<I', image.read(at, 4))[0]
    if word >> 26 != 0b100101:
        return None, f'{word:08x} is not a bl'
    off = (word & 0x3ffffff) << 2
    target = at + (off - (1 << 28) if off & (1 << 27) else off)
    return target, ''


def main():
    pc = int(sys.argv[1], 16)
    kernel = Path(sys.argv[2]) if len(sys.argv) > 2 else OUT / 'kernel/kernel.macho'
    cache_path = Path(sys.argv[3]) if len(sys.argv) > 3 else ROOT / 'UniXNU/out/ipsw/24B156/kernelcache.decompressed'
    raw = cache_path.read_bytes()
    cache = Image(raw)
    owner = None
    for name, (_, at) in cache.entries.items():
        entry = Image(raw, at)
        if any(s['va'] <= pc - 4 < s['va'] + s['size'] for s in entry.sections):
            owner = name
    target, why = follow(cache, pc - 4)
    print(f'call at {pc - 4:#x} in {owner}: original target {target:#x} {why}' if target else f'{owner}: {why}')
    if target is None:
        return
    # Through a stub: adrp x17, page; add x17, x17, off; ldr x16, [x17]; braa x16, x17 -> the GOT slot's fixup target
    words = struct.unpack('<4I', cache.read(target, 16))
    if words[0] & 0x9f000000 == 0x90000000 and words[1] & 0xffc00000 == 0x91000000:
        imm = ((words[0] >> 29) & 3) | (((words[0] >> 5) & 0x7ffff) << 2)
        imm = imm - (1 << 21) if imm & (1 << 20) else imm
        slot = (target & ~0xfff) + (imm << 12) + ((words[1] >> 10) & 0xfff)
        fix = cache.fixups().get(slot)
        print(f'stub {target:#x} -> GOT slot {slot:#x} -> {fix[0]:#x}' if fix else f'stub slot {slot:#x} has no fixup')
        if fix:
            target = fix[0]
    report = json.loads((kernel.with_suffix('.json')).read_text())
    mapping = json.loads((kernel.with_suffix('.map.json')).read_text())
    callers = [k for k, v in report['stubbed'].items() if f'{target:#x}' in v]
    print(f'stubbed for {len(callers)} kexts: {", ".join(callers)}')
    functions = {int(k, 16): v for k, v in mapping['functions'].items()}
    before = [a for a in functions if a < target]
    after = [a for a in functions if a > target]
    for a in sorted(before)[-3:] + sorted(after)[:3]:
        v = functions[a]
        print(f'  matched {a:#x} ({a - target:+#x}) = {v["name"]} +{v["addend"]} at {v["native"]} via {v["how"]}')
    print(f'  first words at the target: {" ".join(f"{w:08x}" for w in words)}')


if __name__ == '__main__':
    main()
