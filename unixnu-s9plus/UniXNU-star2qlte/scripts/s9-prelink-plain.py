#!/usr/bin/env python3
"""The prelink tool of the iOS 27.2.1 profile: UniXNU's emitter, then the kexts' PAC instructions rewritten away.

unixnu-s9plus/docs/ios26-27.md, M2. profiles/os/ios-27.2.1-24B156/profile.toml names this as [kernel.prelink] tool, so
`unixnu build kernel` runs it with emit_prelink.py's arguments (from the build tree). It runs
kits/XnuPrelink/emit_prelink.py unchanged, in this process, with one addition: the plain arm64 kernel has no chained
fixups, so its pointers come from its split-segment records (plain_fixups). Then, in the MH_FILESET it wrote, it rewrites every instruction section of every
entry except the native kernel by s9_pac_rules: the kernel is plain arm64 on a Cortex-A75 without FEAT_PAuth, and kext
code runs at EL1, where an unrewritten retab/blraa/aut* is an undefined-instruction panic. The kernel side
(s9-arm64e-plain-kc-fixups.patch) stores the kexts' authenticated chained fixups as plain pointers.

Data in __text: s9_pac_rules.guard() decides, as for user code (scripts/s9-code-ranges.py): candidates inside a kext's
declared data-in-code regions are left (s9_pac_rewrite.skipped), every other one is rewritten. Words no rule fits (an
ldraa offset out of range) are listed too (unfit), so a run shows what is left for the kernel to trip on, and "suspects"
lists the rewritten words a decodability heuristic would have called data, for review.
"""
import hashlib
import hmac
import json
import os
import struct
import sys
from collections import Counter
from pathlib import Path

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import s9_pac_rules as rules  # noqa: E402


LC_SEGMENT_64, LC_FILESET_ENTRY = 0x19, 0x80000035
CODE = 0x80000000 | 0x00000400
NATIVE = 'com.apple.kernel'


def sections(data, base):
    ncmds, = struct.unpack_from('<I', data, base + 16)
    off = base + 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', data, off)
        if cmd == LC_SEGMENT_64:
            nsects, = struct.unpack_from('<I', data, off + 64)
            for s in range(nsects):
                so = off + 72 + 80 * s
                name = data[so:so + 16].rstrip(b'\0').decode()
                addr, size_, fileoff = struct.unpack_from('<QQI', data, so + 32)
                flags, = struct.unpack_from('<I', data, so + 64)
                yield name, addr, size_, fileoff, flags
        off += size


def entries(data):
    ncmds, = struct.unpack_from('<I', data, 16)
    off = 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', data, off)
        if cmd == LC_FILESET_ENTRY:
            vmaddr, fileoff, stroff = struct.unpack_from('<QQI', data, off + 8)
            yield data[off + stroff:off + size].split(b'\0')[0].decode(), fileoff, vmaddr
        off += size


def fips_seal(data, base):
    """(text offset, text size, seal offset) of an entry's corecrypto-style FIPS seal, or None.

    XnuPrelink's seal_components (fileset_segmented.py) reseals each component whose __fips_hmacs (32 bytes) holds
    HMAC-SHA256, key "\\0", over its __TEXT_EXEC,__text; corecrypto's FIPS POST checks it at boot. The rewrite below
    changes those bytes after that, so the seal is made again here (m3-ios27-boot3: "FIPS Kernel POST Failed (-2074)").
    """
    ncmds, = struct.unpack_from('<I', data, base + 16)
    off, text, seals = base + 32, [], []
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', data, off)
        if cmd == LC_SEGMENT_64:
            nsects, = struct.unpack_from('<I', data, off + 64)
            for s in range(nsects):
                so = off + 72 + 80 * s
                sect, seg = (data[so:so + 16].rstrip(b'\0').decode(), data[so + 16:so + 32].rstrip(b'\0').decode())
                _, sz, fo = struct.unpack_from('<QQI', data, so + 32)
                if sect == '__fips_hmacs':
                    seals.append((fo, sz))
                elif (seg, sect) == ('__TEXT_EXEC', '__text'):
                    text.append((fo, sz))
        off += size
    if not seals:
        return None
    if len(seals) != 1 or seals[0][1] != 32 or len(text) != 1:
        raise ValueError('unexpected FIPS HMAC layout')
    return text[0][0], text[0][1], seals[0][0]


def fips_hmac(data, text_off, text_size):
    return hmac.new(b'\0', bytes(data[text_off:text_off + text_size]), hashlib.sha256).digest()


def rewrite_collection(data):
    report = {'rewritten': Counter(), 'skipped': [], 'unfit': [], 'suspects': [], 'data_regions': 0, 'entries': 0,
              'resealed': {}}
    for name, fileoff, vmaddr in entries(data):
        if name == NATIVE:
            continue
        report['entries'] += 1
        seal = fips_seal(data, fileoff)
        if seal and fips_hmac(data, seal[0], seal[1]) != bytes(data[seal[2]:seal[2] + 32]):
            raise ValueError(f'{name}: its FIPS seal does not cover its __text before the rewrite')
        # Data-in-code regions as addresses: entry offsets count from the kext's header; dataoff is a collection offset.
        regions = [(vmaddr + a, vmaddr + b) for a, b in
                   rules.data_in_code(data, fileoff, lambda dataoff, size: bytes(data[dataoff:dataoff + size]))]
        report['data_regions'] += len(regions)
        for sect, addr, size, off, flags in sections(data, fileoff):
            if not flags & CODE or not size or not off:
                continue
            # Fileset section offsets are file offsets in the collection.
            raw = bytes(data[off:off + size // 4 * 4])
            words = np.frombuffer(raw, dtype='<u4').copy()
            rewrite, skipped, unfit, suspects = rules.guard(words, rules.undecodable(raw),
                                                            rules.data_mask(len(words), addr, regions))
            report['suspects'] += [(name, hex(addr + 4 * int(i)), hex(int(words[i]))) for i in suspects]
            for i in unfit:
                report['unfit'].append((name, hex(addr + 4 * int(i)), hex(int(words[i]))))
            for i in skipped:
                report['skipped'].append((name, hex(addr + 4 * int(i)), hex(int(words[i]))))
            changed = len(rewrite) > 0
            for i in rewrite:
                word = int(words[i])
                words[i] = rules.rewrite(word)
                key = next(n for n, m, v in rules.MATCH if word & m == v)
                report['rewritten'][key] += 1
            if changed:
                data[off:off + len(words) * 4] = words.astype('<u4').tobytes()
        if seal:
            digest = fips_hmac(data, seal[0], seal[1])
            data[seal[2]:seal[2] + 32] = digest
            report['resealed'][name] = digest.hex()
    report['rewritten'] = dict(report['rewritten'])
    report['total'] = sum(report['rewritten'].values())
    return report


def plain_fixups(image):
    """The native kernel's pointers as unauthenticated fixups, from its split-segment records.

    A plain arm64 kernel linked with -add_split_seg_info -kernel (s9-arm64-fileset-link.patch) has no LC_DYLD_CHAINED_FIXUPS:
    like an x86_64 kernel, its pointers are absolute and listed only in the split-segment information. emit_prelink.py reads
    the native kernel's chained fixups to rebuild the collection's, so this gives it one entry per pointer record (kinds 2
    and 13), checked against the word at the site: (target, auth 0, no key, no diversity, no address diversity).
    """
    from fileset_layout import split_references
    out = {}
    for kind, si, so, ti, to in split_references(image):
        if kind not in (2, 13):
            continue
        source = (image.sections[si - 1]['va'] if si else image.base) + so
        target = (image.sections[ti - 1]['va'] if ti else image.base) + to
        value = int.from_bytes(image.read(source, 8), 'little')
        if value != target:
            raise ValueError(f'native pointer at {source:#x} is {value:#x}, its split-segment target {target:#x}')
        out[source] = (target, 0, None, None, None)
    return out


def reviewed_board_records():
    """The board's reviewed identities (profiles/os/*/fileset-*-symbols.json), next to the kit's own fixtures.

    XnuPrelink's matcher reads hand-reviewed pairings from kits/XnuPrelink/fixtures/fileset-*-symbols.json, pinned to the
    original kernelcache's sha256. That directory is UniXNU's (the build tree links it), so the board's records are added
    here, in this process: Matcher.reviewed_records yields them after the kit's, and matcher_signature covers their bytes,
    so a cached map made without them is rebuilt. m3-ios27-boot2: _strncmp, which the matcher left unmapped.
    """
    import fileset_match
    # The build runs a copy of this script in its tree (cwd); the profiles are UniXNU's profiles/os, which links this board's.
    roots = [Path(__file__).resolve().parents[1], *Path.cwd().resolve().parents]
    profiles = next((root / 'profiles/os' for root in roots if (root / 'profiles/os').is_dir()), None)
    paths = sorted(profiles.glob('*/fileset-*-symbols.json')) if profiles else []
    print(f's9 reviewed records: {len(paths)} under {profiles}')
    if not paths:
        return
    original_records, original_signature = fileset_match.Matcher.reviewed_records, fileset_match.matcher_signature

    def reviewed_records(self, inputs):
        yield from original_records(self, inputs)
        for path in paths:
            record = json.loads(path.read_text())
            pinned = record['inputs']
            if (pinned['kernelcache_sha256'], pinned['entry']) == (inputs['kernelcache_sha256'], inputs['entry']):
                yield record

    def matcher_signature():
        digest = hashlib.sha256(original_signature().encode())
        for path in paths:
            digest.update(path.name.encode() + b'\0' + path.read_bytes())
        return digest.hexdigest()
    fileset_match.Matcher.reviewed_records = reviewed_records
    fileset_match.matcher_signature = matcher_signature
    # Reviewed sites (one component's GOT slot bound to a named native object): fileset_emit.reviewed_sites reads only the
    # kit's fixtures, so the board's are added the same way. m4-ios27-root5: AMFI's PAGE_SHIFT_CONST slot.
    try:
        import fileset_emit
    except ImportError:
        return
    original_sites = fileset_emit.reviewed_sites

    def reviewed_sites(inputs, native, collection_slide):
        sites = original_sites(inputs, native, collection_slide)
        names = {name: address for address, symbols in native.symbols().items() for name in symbols}
        for path in paths:
            record = json.loads(path.read_text())
            pinned = record['inputs']
            if (pinned['kernelcache_sha256'], pinned['entry']) != (inputs['kernelcache_sha256'], inputs['entry']):
                continue
            for entry in record.get('sites', []):
                if not entry.get('evidence'):
                    raise ValueError('Reviewed site requires recorded evidence')
                if entry['native_symbol'] not in names:
                    raise ValueError(f'Reviewed site names a missing native symbol: {entry["native_symbol"]}')
                sites[(int(entry['site'], 16) + collection_slide) & fileset_emit.MASK64] = names[entry['native_symbol']]
        print(f's9 reviewed sites: {len(sites)}')
        return sites
    fileset_emit.reviewed_sites = reviewed_sites


def run_emitter(args):
    """kits/XnuPrelink/emit_prelink.py in this process, its chained-fixup reader falling back to plain_fixups()."""
    import runpy
    kit = os.path.abspath('kits/XnuPrelink')
    sys.path.insert(0, kit)
    import kc_image
    original = kc_image.Image.fixups

    def fixups(self):
        if self.command(0x80000034) is None and self.command(0x1e) is not None:
            return plain_fixups(self)
        return original(self)
    kc_image.Image.fixups = fixups
    reviewed_board_records()
    saved = sys.argv
    sys.argv = [os.path.join(kit, 'emit_prelink.py'), *args]
    try:
        runpy.run_path(sys.argv[0], run_name='__main__')
    finally:
        sys.argv = saved


def main():
    args = sys.argv[1:]
    run_emitter(args)
    output = Path(args[args.index('--output') + 1])
    data = bytearray(output.read_bytes())
    if struct.unpack_from('<I', data, 12)[0] != 12:
        raise SystemExit(f'{output}: not an MH_FILESET; the 24B156 profile expects the fileset path')
    report = rewrite_collection(data)
    # The collection's cpusubtype follows the native kernel's (plain arm64, 0): DarwinBoot's ParseKernel refuses a fileset
    # whose com.apple.kernel header has another cpusubtype than the collection's (EFI_LOAD_ERROR, "boot refused; firmware
    # retained"), and the menu then sits on UniXNU's screen with no watchdog armed (m3-ios27-boot1, 2026-11-23: 0xc0000002
    # against 0). The kexts' own headers keep arm64e; only the native one is compared.
    native = next(fileoff for name, fileoff, _ in entries(data) if name == NATIVE)
    collection_subtype, = struct.unpack_from('<I', data, 8)
    native_subtype, = struct.unpack_from('<I', data, native + 8)
    if collection_subtype != native_subtype:
        struct.pack_into('<I', data, 8, native_subtype)
        report['collection_cpusubtype'] = {'was': hex(collection_subtype), 'now': hex(native_subtype)}
    tmp = output.with_suffix('.s9tmp')
    tmp.write_bytes(data)
    os.replace(tmp, output)
    record = output.with_suffix('.json')
    if record.is_file():
        saved = json.loads(record.read_text())
        saved['s9_pac_rewrite'] = report
        record.write_text(json.dumps(saved, indent=2) + '\n')
    print(f's9 PAC rewrite: {report["total"]} words in {report["entries"]} entries, '
          f'{len(report["skipped"])} in data-in-code regions ({report["data_regions"]} regions), '
          f'{len(report["unfit"])} without a fitting rule, {len(report["suspects"])} suspects, '
          f'FIPS seals remade: {", ".join(report["resealed"]) or "none"}')


if __name__ == '__main__':
    main()
