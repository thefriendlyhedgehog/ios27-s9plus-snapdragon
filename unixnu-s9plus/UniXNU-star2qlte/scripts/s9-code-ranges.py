#!/usr/bin/env python3
"""The code-range manifest of the page-in rewriter (s9-pac-pagein.patch), built on the Mac from the OS images.

unixnu-s9plus/docs/ios26-27.md section 4.

  s9-code-ranges.py --output S9CodeRanges.bin [--report report.json] ROOT [ROOT ...]

ROOT is the mount point of a volume: the OS and the Cryptex1 SystemOS image of the build, both read-only. Every signed
arm64e Mach-O slice under it, and every dyld shared cache file, becomes one manifest entry, keyed by the CDHash the kernel
validates its pages with (the code directory of the best hash type, as cs_blob_init picks it, truncated to 20 bytes):
  - its ranges: the file ranges of its instruction sections (S_ATTR_PURE_INSTRUCTIONS or S_ATTR_SOME_INSTRUCTIONS). In a
    shared cache file, every image's instruction sections, plus the executable bytes no image's __TEXT covers (the stub
    islands dyld builds outside any image, but also the main file's header and metadata: there the decodability heuristic
    decides, and its suspects become excludes);
  - its excludes: the rule candidates inside the image's declared data-in-code regions (LC_DATA_IN_CODE). The rule is the
    kernel pass's too (scripts/s9_pac_rules.py guard(), as scripts/s9-prelink-plain.py uses it). The report also lists
    "suspects": rewritten candidates a decodability heuristic would call data, for review.
FairPlay-encrypted slices (LC_ENCRYPTION_INFO_64 cryptid != 0) are left out: their pages are ciphertext.
The manifest layout is in s9-pac-pagein.patch (bsd/kern/s9_pac_pagein.c). The report lists the counts per file.
Read the images as untrusted data: run with python3 -I.
"""
import argparse
import hashlib
import json
import os
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import s9_pac_rules as rules  # noqa: E402

CPU_ARM64, SUB_ARM64E = 0x0100000C, 2
CODE = 0x80000000 | 0x00000400
LC_SEGMENT_64, LC_CODE_SIGNATURE, LC_ENCRYPTION_INFO_64 = 0x19, 0x1D, 0x2C
# CS_HASHTYPE_*: SHA1 1, SHA256 2, SHA256_TRUNCATED 3, SHA384 4; XNU prefers SHA384 > SHA256 > SHA256_TRUNCATED > SHA1.
HASH_RANK = {4: 3, 2: 2, 3: 1, 1: 0}
HASH_FN = {1: 'sha1', 2: 'sha256', 3: 'sha256', 4: 'sha384'}

undecodable, guard = rules.undecodable, rules.guard


def cdhash(buf, sig_off, sig_size):
    """The CDHash of the best code directory in the signature superblob at buf[sig_off:], or None."""
    blob = buf[sig_off:sig_off + sig_size]
    if len(blob) < 12 or struct.unpack_from('>I', blob, 0)[0] != 0xFADE0CC0:
        return None
    count = struct.unpack_from('>I', blob, 8)[0]
    best = None
    for i in range(min(count, 64)):
        slot, off = struct.unpack_from('>II', blob, 12 + 8 * i)
        if slot != 0 and not 0x1000 <= slot < 0x1005:
            continue
        if off + 40 > len(blob) or struct.unpack_from('>I', blob, off)[0] != 0xFADE0C02:
            continue
        length = struct.unpack_from('>I', blob, off + 4)[0]
        htype = blob[off + 37]
        if htype not in HASH_RANK or off + length > len(blob):
            continue
        if best is None or HASH_RANK[htype] > HASH_RANK[best[0]]:
            best = (htype, blob[off:off + length])
    if best is None:
        return None
    return hashlib.new(HASH_FN[best[0]], best[1]).digest()[:20]


def merge(ranges):
    out = []
    for a, b in sorted(ranges):
        if out and a <= out[-1][1]:
            out[-1][1] = max(out[-1][1], b)
        else:
            out.append([a, b])
    return [(a, b) for a, b in out if b > a]


def scan_ranges(buf, ranges, data=(), heuristic=False):
    """Rewrites, excludes (byte offsets in buf), unfit words, counts per rule and suspects over ranges of buf.
    data: the data-in-code regions, as (start, end) byte offsets in buf. heuristic: for ranges outside any image (a shared
    cache's islands), the decodability heuristic decides: its suspects are excluded, not rewritten."""
    rewrites, excludes, unfit, suspects = 0, [], 0, []
    by_rule = {}
    for a, b in ranges:
        a4, b4 = (a + 3) & ~3, b & ~3
        if b4 <= a4:
            continue
        chunk = bytes(buf[a4:b4])
        words = np.frombuffer(chunk, dtype='<u4')
        bad = undecodable(chunk)
        rw, ex, uf, sus = guard(words, bad, rules.data_mask(len(words), a4, data))
        if heuristic and len(sus):
            rw = np.setdiff1d(rw, sus)
            ex = np.union1d(ex, sus)
        else:
            suspects += [a4 + 4 * int(i) for i in sus]
        rewrites += len(rw)
        unfit += len(uf)
        excludes += [a4 + 4 * int(i) for i in ex]
        for i in rw:
            w = int(words[i])
            key = next(n for n, m, v in rules.MATCH if w & m == v)
            by_rule[key] = by_rule.get(key, 0) + 1
    return rewrites, sorted(excludes), unfit, by_rule, suspects


# ---------- Mach-O slices ----------
def slices(buf):
    magic = struct.unpack_from('>I', buf, 0)[0] if len(buf) >= 4 else 0
    if magic in (0xCAFEBABE, 0xCAFEBABF):
        n = struct.unpack_from('>I', buf, 4)[0]
        for i in range(min(n, 32)):
            if magic == 0xCAFEBABF:
                ct, st, off, size = struct.unpack_from('>iIQQ', buf, 8 + 32 * i)
            else:
                ct, st, off, size = struct.unpack_from('>iIII', buf, 8 + 20 * i)
            yield ct, st, off, size
    elif len(buf) >= 32 and struct.unpack_from('<I', buf, 0)[0] == 0xFEEDFACF:
        ct, st = struct.unpack_from('<iI', buf, 4)
        yield ct, st, 0, len(buf)


def load_commands(buf, base):
    magic, ct, st, ftype, ncmds, sizeofcmds = struct.unpack_from('<IiIIII', buf, base)
    if magic != 0xFEEDFACF:
        return
    off, end = base + 32, base + 32 + sizeofcmds
    for _ in range(ncmds):
        if off + 8 > end:
            return
        cmd, size = struct.unpack_from('<II', buf, off)
        if size < 8:
            return
        yield cmd, off, size
        off += size


def macho_entry(rel, buf, base, size):
    """The manifest entry of the arm64e slice at buf[base:base+size], or a reason it has none."""
    sl = memoryview(buf)[base:base + size]
    ranges, sig, encrypted = [], None, False
    for cmd, off, csize in load_commands(buf, base):
        if cmd == LC_SEGMENT_64:
            nsects = struct.unpack_from('<I', buf, off + 64)[0]
            for s in range(nsects):
                so = off + 72 + 80 * s
                ssize, soff = struct.unpack_from('<QI', buf, so + 40)
                flags = struct.unpack_from('<I', buf, so + 64)[0]
                if flags & CODE and ssize and soff:
                    ranges.append((soff, soff + ssize))
        elif cmd == LC_CODE_SIGNATURE:
            sig = struct.unpack_from('<II', buf, off + 8)
        elif cmd == LC_ENCRYPTION_INFO_64:
            if struct.unpack_from('<I', buf, off + 16)[0]:
                encrypted = True
    if encrypted:
        return None, 'encrypted'
    if sig is None:
        return None, 'unsigned'
    h = cdhash(sl, sig[0], sig[1])
    if h is None:
        return None, 'no code directory'
    ranges = merge(ranges)
    data = rules.data_in_code(buf, base)          # header-relative = slice-relative file offsets
    rw, ex, uf, by_rule, sus = scan_ranges(sl, ranges, data)
    return dict(path=rel, cdhash=h.hex(), ranges=ranges, excludes=ex, rewrites=rw, unfit=uf, rules=by_rule,
                data_regions=len(data), suspects=[hex(x) for x in sus[:20]], suspect_count=len(sus)), None


def scan_file(args):
    root, rel, layout = args
    p = os.path.join(root, rel)
    try:
        with open(p, 'rb') as f:
            buf = f.read()
    except OSError as e:
        return [], [(rel, f'unreadable: {e.strerror}')]
    if buf[:7] == b'dyld_v1':
        return scan_cache_file(rel, buf, layout)
    out, skipped = [], []
    for ct, st, off, size in slices(buf):
        if ct == CPU_ARM64 and (st & 0xFFFFFF) == SUB_ARM64E:
            entry, why = macho_entry(rel, buf, off, size)
            if entry:
                out.append(entry)
            else:
                skipped.append((rel, why))
    return out, skipped


# ---------- dyld shared cache ----------
def cache_maps(buf):
    mo, mc = struct.unpack_from('<II', buf, 16)
    return [struct.unpack_from('<QQQII', buf, mo + 32 * i) for i in range(mc)]


def cache_images(directory):
    """(address, path) of every image, from the main cache file of directory."""
    main = os.path.join(directory, 'dyld_shared_cache_arm64e')
    with open(main, 'rb') as f:
        hdr = f.read(0x400)
        io, ic = struct.unpack_from('<II', hdr, 0x1C0)
        if ic == 0:
            io, ic = struct.unpack_from('<II', hdr, 0x18)
        f.seek(io)
        raw = f.read(32 * ic)
        out = []
        for i in range(ic):
            addr, mt, ino, pathoff, pad = struct.unpack_from('<QQQII', raw, 32 * i)
            f.seek(pathoff)
            out.append((addr, f.read(1024).split(b'\0')[0].decode(errors='replace')))
    return out


def cache_sections(directory):
    """Per cache directory: the images' __TEXT segments and instruction sections, as address ranges. Reads headers only."""
    handles = {}
    for n in sorted(os.listdir(directory)):
        p = os.path.join(directory, n)
        if n.startswith('dyld_shared_cache_arm64e') and os.path.isfile(p):
            f = open(p, 'rb')
            if f.read(7) == b'dyld_v1':
                f.seek(0)
                handles[n] = (f, cache_maps(f.read(0x10000)))
            else:
                f.close()

    def read(addr, size):
        for f, maps in handles.values():
            for a, s, fo, mx, ip in maps:
                if a <= addr and addr + size <= a + s:
                    f.seek(fo + addr - a)
                    return f.read(size)
        return None

    text, code, data = [], [], []
    try:
        for addr, path in cache_images(directory):
            hdr = read(addr, 0x8000)
            if not hdr:
                continue
            le = [struct.unpack_from('<QQQ', hdr, off + 24) for cmd, off, size in load_commands(hdr, 0)
                  if cmd == LC_SEGMENT_64 and hdr[off + 8:off + 24].rstrip(b'\0') == b'__LINKEDIT']
            if le:
                le_addr, _, le_fileoff = le[0]
                # dataoff is a cache-file offset in the LINKEDIT's own file: its address is le_addr + (dataoff - fileoff)
                for o, e in rules.data_in_code(hdr, 0, lambda dataoff, size: read(le_addr + dataoff - le_fileoff, size) or b''):
                    data.append((addr + o, addr + e))
            for cmd, off, size in load_commands(hdr, 0):
                if cmd != LC_SEGMENT_64:
                    continue
                seg = hdr[off + 8:off + 24].rstrip(b'\0')
                vmaddr, vmsize = struct.unpack_from('<QQ', hdr, off + 24)
                if seg == b'__TEXT':
                    text.append((vmaddr, vmaddr + vmsize))
                nsects = struct.unpack_from('<I', hdr, off + 64)[0]
                for s in range(nsects):
                    so = off + 72 + 80 * s
                    saddr, ssize = struct.unpack_from('<QQ', hdr, so + 32)
                    flags = struct.unpack_from('<I', hdr, so + 64)[0]
                    if flags & CODE and ssize:
                        code.append((saddr, saddr + ssize))
    finally:
        for f, _ in handles.values():
            f.close()
    return merge(text), merge(code), merge(data)


def subtract(ranges, holes):
    out = []
    for a, b in ranges:
        cur = a
        for h0, h1 in holes:
            if h1 <= cur or h0 >= b:
                continue
            if h0 > cur:
                out.append((cur, h0))
            cur = max(cur, h1)
        if cur < b:
            out.append((cur, b))
    return out


def scan_cache_file(rel, buf, layout):
    sig_off, sig_size = struct.unpack_from('<QQ', buf, 0x28)
    h = cdhash(memoryview(buf), sig_off, sig_size) if sig_size else None
    if h is None:
        return [], [(rel, 'cache file without a code directory')]
    text, code, data_addr = layout
    ranges, island_ranges, islands, data = [], [], 0, []
    for a, s, fo, mx, ip in cache_maps(buf):
        data += [(fo + max(a, x) - a, fo + min(a + s, y) - a) for x, y in data_addr if x < a + s and y > a]
        if not ip & 4:                       # VM_PROT_EXECUTE
            continue
        inside = [(max(a, x), min(a + s, y)) for x, y in code if x < a + s and y > a]
        # Executable bytes no image's __TEXT covers: the stub islands dyld builds (auth stubs in the even subcaches), padding,
        # and the main file's own header and metadata (data). The heuristic decides there.
        outside = subtract([(a, a + s)], text)
        islands += sum(y - x for x, y in outside)
        ranges += [(fo + x - a, fo + y - a) for x, y in merge(inside)]
        island_ranges += [(fo + x - a, fo + y - a) for x, y in outside]
    ranges = merge(ranges)
    # The dyld_cache_header itself (up to mappingOffset, where its tables start) is never code. m4-ios27-root15: in the 16 KiB
    # subcache .27, whose one page is header and code, the heuristic passed a header word at 0x60 as ldraa; the page-in
    # rewrite changed it, dyld's check that the mmap()ed first page matches pread() failed ("first page of mmap()ed shared
    # cache not valid", lost with the subcache's load info), and launchd had no shared cache.
    header_end = struct.unpack_from('<I', buf, 0x10)[0]
    island_ranges = subtract(merge(island_ranges), [(0, header_end)])
    rw, ex, uf, by_rule, sus = scan_ranges(memoryview(buf), ranges, data)
    rw2, ex2, uf2, by_rule2, _ = scan_ranges(memoryview(buf), island_ranges, data, heuristic=True)
    for k, v in by_rule2.items():
        by_rule[k] = by_rule.get(k, 0) + v
    rw, ex, uf = rw + rw2, sorted(ex + ex2), uf + uf2
    # dyld compares each cache file's first page (16 KiB) as mapped with the file's bytes, so a rewrite there loses the cache
    first_page = (scan_ranges(memoryview(buf), merge(subtract(ranges, [(0x4000, 1 << 62)])), data)[0] +
                  scan_ranges(memoryview(buf), merge(subtract(island_ranges, [(0x4000, 1 << 62)])), data, heuristic=True)[0])
    ranges = merge(ranges + island_ranges)
    problems = [(rel, f'{first_page} rewrites in the first page, which dyld compares with the file')] if first_page else []
    return [dict(path=rel, cdhash=h.hex(), ranges=ranges, excludes=ex, rewrites=rw, unfit=uf, rules=by_rule,
                 islands=islands, data_regions=len(data), suspects=[hex(x) for x in sus[:20]], suspect_count=len(sus),
                 first_page_rewrites=first_page)], problems


# ---------- the tree and the manifest ----------
def candidates_in(root):
    for d, dirs, files in os.walk(root):
        dirs.sort()
        for n in sorted(files):
            p = os.path.join(d, n)
            if os.path.islink(p) or not os.path.isfile(p):
                continue
            try:
                with open(p, 'rb') as f:
                    head = f.read(8)
            except OSError:
                continue
            if head[:4] in (b'\xca\xfe\xba\xbe', b'\xca\xfe\xba\xbf', b'\xcf\xfa\xed\xfe') or \
               (head[:7] == b'dyld_v1' and n.startswith('dyld_shared_cache_arm64e')):
                yield root, os.path.relpath(p, root)


def write_manifest(entries, path):
    entries = sorted(entries, key=lambda e: bytes.fromhex(e['cdhash']))
    files, ranges, excludes = bytearray(), bytearray(), bytearray()
    nr = ne = 0
    for e in entries:
        for a, b in e['ranges']:
            if b > 0xFFFFFFFF:
                raise SystemExit(f'{e["path"]}: a range beyond 4 GiB')
            ranges += struct.pack('<II', a, b - a)
        for x in e['excludes']:
            excludes += struct.pack('<I', x)
        files += bytes.fromhex(e['cdhash']) + struct.pack('<IIIII', nr, len(e['ranges']), ne, len(e['excludes']),
                                                          min(e['rewrites'], 0xFFFFFFFF))
        nr += len(e['ranges'])
        ne += len(e['excludes'])
    size = 32 + len(files) + len(ranges) + len(excludes)
    header = b'S9CODER1' + struct.pack('<IIIIQ', 1, len(entries), nr, ne, size)
    with open(path + '.tmp', 'wb') as f:
        f.write(header + files + ranges + excludes)
    os.replace(path + '.tmp', path)
    return size, nr, ne


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--output', required=True)
    ap.add_argument('--report')
    ap.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) - 2))
    ap.add_argument('roots', nargs='+')
    args = ap.parse_args()
    work, layouts = [], {}
    for root, rel in (w for r in args.roots for w in candidates_in(r)):
        layout = None
        if os.path.basename(rel).startswith('dyld_shared_cache_arm64e'):
            d = os.path.dirname(os.path.join(root, rel))
            if d not in layouts:
                layouts[d] = cache_sections(d)
                print(f'{d}: {len(layouts[d][1])} code ranges, {len(layouts[d][2])} data-in-code regions in the images',
                      file=sys.stderr)
            layout = layouts[d]
        work.append((root, rel, layout))
    print(f'{len(work)} Mach-O and cache files under {len(args.roots)} roots', file=sys.stderr)
    entries, skipped = [], []
    with ProcessPoolExecutor(args.jobs) as pool:
        for i, (out, skip) in enumerate(pool.map(scan_file, work, chunksize=4)):
            entries += out
            skipped += skip
            if (i + 1) % 500 == 0:
                print(f'  {i + 1}/{len(work)}', file=sys.stderr)
    seen = {}
    for e in entries:
        if e['cdhash'] in seen:
            e['duplicate_of'] = seen[e['cdhash']]
        else:
            seen[e['cdhash']] = e['path']
    unique = [e for e in entries if 'duplicate_of' not in e]
    size, nr, ne = write_manifest(unique, args.output)
    total = sum(e['rewrites'] for e in unique)
    by_rule = {}
    for e in unique:
        for k, v in e['rules'].items():
            by_rule[k] = by_rule.get(k, 0) + v
    summary = dict(files=len(unique), duplicates=len(entries) - len(unique), ranges=nr, excludes=ne, bytes=size,
                   rewrites=total, unfit=sum(e['unfit'] for e in unique), rules=by_rule,
                   cache_islands=sum(e.get('islands', 0) for e in unique),
                   data_regions=sum(e.get('data_regions', 0) for e in unique),
                   suspects=sum(e.get('suspect_count', 0) for e in unique),
                   skipped={k: sum(1 for _, w in skipped if w == k) for k in sorted({w for _, w in skipped})})
    print(json.dumps(summary, indent=2))
    if args.report:
        with open(args.report, 'w') as f:
            json.dump(dict(summary=summary, skipped=skipped,
                           files=[{k: v for k, v in e.items() if k not in ('ranges', 'excludes')} | {
                               'ranges': len(e['ranges']), 'excludes': len(e['excludes'])} for e in entries]), f, indent=1)


if __name__ == '__main__':
    main()
