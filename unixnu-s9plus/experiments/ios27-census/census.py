"""PAC and unsupported-instruction census of arm64e code.

  census.py dsc <shared-cache-dir> <out.json>      every image of a dyld shared cache (main + subcaches)
  census.py kc <kernelcache.macho> <out.json>      every fileset entry of a decompressed kernelcache
  census.py tree <root> <out.json>                 every Mach-O file under a directory

Only sections marked as instructions (S_ATTR_PURE_INSTRUCTIONS / S_ATTR_SOME_INSTRUCTIONS) are scanned,
word-aligned from the section start. Inputs are untrusted: everything is parsed with bounds checks.
"""
import json
import os
import struct
import sys
from collections import Counter, defaultdict

import numpy as np
import capstone

_MD = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
FREQUENT = {'bti', 'paci/auti{a,b}{sp,z}', 'pac/aut*1716', 'xpaclri', 'retab', 'blraa', 'braa', 'blrab', 'brab'}


def looks_like_code(w, i, radius=6):
    lo, hi = max(0, i - radius), min(len(w), i + radius + 1)
    blob = w[lo:hi].tobytes()
    n = sum(1 for _ in _MD.disasm_lite(blob, 0))
    # disasm_lite stops at the first undefined word
    return n == hi - lo

# (name, group, mask, value). Groups: pac-hint (NOP on the A75), pac (UNDEFINED), v8.3+/other (UNDEFINED).
CLASSES = [
    # hint space: NOPs without FEAT_PAuth (counted for scale only)
    ('pac/aut*1716', 'hint', 0xFFFFFF1F, 0xD503211F),
    ('xpaclri', 'hint', 0xFFFFFFFF, 0xD50320FF),
    ('paci/auti{a,b}{sp,z}', 'hint', 0xFFFFFF1F, 0xD503231F),
    ('bti', 'hint', 0xFFFFFF3F, 0xD503241F),
    # non-hint PAC
    ('retaa', 'pac', 0xFFFFFFFF, 0xD65F0BFF),
    ('retab', 'pac', 0xFFFFFFFF, 0xD65F0FFF),
    ('braaz', 'pac', 0xFFFFFC1F, 0xD61F081F),
    ('brabz', 'pac', 0xFFFFFC1F, 0xD61F0C1F),
    ('blraaz', 'pac', 0xFFFFFC1F, 0xD63F081F),
    ('blrabz', 'pac', 0xFFFFFC1F, 0xD63F0C1F),
    ('braa', 'pac', 0xFFFFFC00, 0xD71F0800),
    ('brab', 'pac', 0xFFFFFC00, 0xD71F0C00),
    ('blraa', 'pac', 0xFFFFFC00, 0xD73F0800),
    ('blrab', 'pac', 0xFFFFFC00, 0xD73F0C00),
    ('eretaa', 'pac', 0xFFFFFFFF, 0xD69F0BFF),
    ('eretab', 'pac', 0xFFFFFFFF, 0xD69F0FFF),
    ('pacga', 'pac', 0xFFE0FC00, 0x9AC03000),
    ('ldraa/ldrab', 'pac', 0xFF200400, 0xF8200400),
    # PAC*/AUT*/XPAC* data-processing (1 source) are split below by opcode
    ('dp1-pac', 'pac', 0xFFFF0000, 0xDAC10000),
    # v8.3
    ('fjcvtzs', 'v8.3', 0xFFFFFC00, 0x1E7E0000),
    ('fcmla(vec)', 'v8.3', 0xBF20E400, 0x2E00C400),
    ('fcmla(elem)', 'v8.3', 0xBF009400, 0x2F001000),
    ('fcadd', 'v8.3', 0xBF20EC00, 0x2E00E400),
    # v8.4
    ('ldapur*/stlur* (LRCPC2)', 'v8.4', 0x3F200C00, 0x19000000),
    ('cfinv', 'v8.4', 0xFFFFFFFF, 0xD500401F),
    ('rmif', 'v8.4', 0xFFE07C10, 0xBA000400),
    ('setf8/setf16', 'v8.4', 0xFFFFBC1F, 0x3A00080D),
    ('fmlal/fmlsl(vec) (FHM)', 'v8.4', 0xBF60FC00, 0x0E20EC00),
    ('fmlal2/fmlsl2(vec) (FHM)', 'v8.4', 0xBF60FC00, 0x2E20CC00),
    ('fmlal*(elem) (FHM)', 'v8.4', 0xBFC0B400, 0x0F800000),
    # v8.2 optional features the A75 lacks
    ('sha512h/h2/su1,rax1', 'v8.2-opt', 0xFFE0F000, 0xCE608000),
    ('sha512su0', 'v8.2-opt', 0xFFFFFC00, 0xCEC08000),
    ('eor3/bcax (SHA3)', 'v8.2-opt', 0xFFC08000, 0xCE000000),
    ('xar (SHA3)', 'v8.2-opt', 0xFFE00000, 0xCE800000),
    ('sm3/sm4', 'v8.2-opt', 0xFFE0C000, 0xCE400000),
    # v8.5
    ('axflag/xaflag (FlagM2)', 'v8.5', 0xFFFFFFDF, 0xD500401F | 0x20),
    ('frint32/64', 'v8.5', 0xFFBE7C00, 0x1E284000),
    ('frint32/64(vec)', 'v8.5', 0xBFBFEC00, 0x0E21E800),
    ('sb', 'v8.5', 0xFFFFFFFF, 0xD50330FF),
    ('irg/gmi (MTE)', 'v8.5', 0xFFE0F800, 0x9AC01000),
    ('subp(s) (MTE)', 'v8.5', 0xDFE0FC00, 0x9AC00000),
    ('addg/subg (MTE)', 'v8.5', 0xBFC0C000, 0x91800000),
    # v8.6
    ('bfcvt', 'v8.6', 0xFFFFFC00, 0x1E634000),
    ('bfcvtn/n2', 'v8.6', 0xBFFFFC00, 0x0EA16800),
    ('bfdot(vec)', 'v8.6', 0xBFE0FC00, 0x2E40FC00),
    ('bfmmla', 'v8.6', 0xFFE0FC00, 0x6E40EC00),
    ('bfmlalb/t(vec)', 'v8.6', 0xBFE0FC00, 0x2EC0FC00),
    ('smmla/ummla/usmmla (I8MM)', 'v8.6', 0xDFE0F400, 0x4E80A400),
    ('usdot(vec) (I8MM)', 'v8.6', 0xBFE0FC00, 0x0E809C00),
    # v8.7+/v9
    ('cpy*/set* (MOPS)', 'v8.8', 0x3F200C00, 0x19000400),
    ('msr svcr / smstart/smstop (SME)', 'v9', 0xFFFFF0FF, 0xD503407F),
    ('msr dit,#imm', 'v8.4', 0xFFFFF0FF, 0xD503405F),
    ('msr/mrs dit (reg)', 'v8.4', 0xFFDFFFE0, 0xD51B42A0),
    ('msr ssbs,#imm', 'v8.5', 0xFFFFF0FF, 0xD503403F),
    ('msr/mrs ssbs (reg)', 'v8.5', 0xFFDFFFE0, 0xD51B42C0),
    ('msr tco / mrs tco (MTE)', 'v8.5', 0xFFDFFFE0, 0xD51B42E0),
    ('wfet/wfit', 'v8.7', 0xFFFFFFC0, 0xD5031000),
]
CLASSES = [c for c in CLASSES if c[0] != 'axflag/xaflag (FlagM2)'] + [
    ('axflag (FlagM2)', 'v8.5', 0xFFFFFFFF, 0xD500405F),
    ('xaflag (FlagM2)', 'v8.5', 0xFFFFFFFF, 0xD500403F)]

DP1 = {0: 'pacia', 1: 'pacib', 2: 'pacda', 3: 'pacdb', 4: 'autia', 5: 'autib', 6: 'autda', 7: 'autdb',
       8: 'paciza', 9: 'pacizb', 10: 'pacdza', 11: 'pacdzb', 12: 'autiza', 13: 'autizb', 14: 'autdza', 15: 'autdzb',
       16: 'xpaci', 17: 'xpacd'}

S_ATTR_PURE_INSTRUCTIONS, S_ATTR_SOME_INSTRUCTIONS = 0x80000000, 0x00000400
CPU_ARM64 = 0x0100000C


class Tally:
    def __init__(self):
        self.total = Counter()        # class -> count
        self.images = defaultdict(Counter)  # image -> class -> count
        self.words = 0
        self.ldra = Counter()          # offset bucket -> count
        self.samples = defaultdict(list)  # class -> [(image, addr, word)]
        self.nimages = 0
        self.data = Counter()           # class -> hits rejected as data

    def scan(self, image, addr, data):
        n = len(data) // 4
        if n == 0:
            return
        w = np.frombuffer(data[:n * 4], dtype='<u4')
        self.words += n
        for name, group, mask, value in CLASSES:
            hit = (w & np.uint32(mask)) == np.uint32(value)
            if name == 'dp1-pac':
                idx = np.nonzero(hit)[0]
                ops = (w[idx] >> 10) & 0x3F
                ok = ops <= 17
                # Z forms require Rn == 31
                zform = (ops >= 8) & (ops <= 17)
                ok &= ~zform | (((w[idx] >> 5) & 31) == 31)
                for op, cnt in zip(*np.unique(ops[ok], return_counts=True)):
                    k = DP1[int(op)]
                    self.total[k] += int(cnt)
                    self.images[image][k] += int(cnt)
                continue
            c = int(np.count_nonzero(hit))
            if not c:
                continue
            idx = np.nonzero(hit)[0]
            if name not in FREQUENT and group != 'hint':
                code = [i for i in idx if looks_like_code(w, int(i))]
                self.data[name] += c - len(code)
                c = len(code)
                idx = np.array(code, dtype=np.int64)
                if not c:
                    continue
            self.total[name] += c
            self.images[image][name] += c
            if len(self.samples[name]) < 40:
                for i in idx[:4]:
                    self.samples[name].append((image, addr + 4 * int(i), int(w[i])))
            if name == 'ldraa/ldrab':
                for word in w[idx]:
                    word = int(word)
                    imm = ((word >> 12) & 0x1FF) | (((word >> 22) & 1) << 9)
                    if imm & 0x200:
                        imm -= 0x400
                    off = imm * 8
                    wb = (word >> 11) & 1
                    if wb:
                        b = 'pre-index'
                    elif off == 0:
                        b = '0'
                    elif 0 < off:
                        b = '+1..+4088 (LDR uimm ok)'
                    elif off >= -256:
                        b = '-8..-256 (LDUR ok)'
                    else:
                        b = '< -256 (needs island)'
                    self.ldra[b] += 1

    def report(self):
        return {'words': self.words, 'images': self.nimages,
                'total': dict(self.total.most_common()),
                'ldraa_offsets': dict(self.ldra), 'rejected_as_data': dict(self.data),
                'per_image': {k: dict(v) for k, v in self.images.items()},
                'samples': {k: [(i, hex(a), hex(x)) for i, a, x in v] for k, v in self.samples.items()}}


def u32(b, o):
    return struct.unpack_from('<I', b, o)[0]


def macho_sections(buf, base):
    """Yield (segname, sectname, addr, offset, size, flags) of a 64-bit Mach-O at buf[base:]."""
    magic, cputype, subtype, ftype, ncmds, sizeofcmds = struct.unpack_from('<IiIIII', buf, base)
    if magic != 0xFEEDFACF:
        return
    off = base + 32
    end = off + sizeofcmds
    for _ in range(ncmds):
        if off + 8 > end:
            break
        cmd, size = struct.unpack_from('<II', buf, off)
        if size < 8:
            break
        if cmd == 0x19:  # LC_SEGMENT_64
            segname = buf[off + 8:off + 24].rstrip(b'\0').decode(errors='replace')
            nsects = u32(buf, off + 64)
            for s in range(nsects):
                so = off + 72 + 80 * s
                sect = buf[so:so + 16].rstrip(b'\0').decode(errors='replace')
                addr, ssize, soff = struct.unpack_from('<QQI', buf, so + 32)
                flags = u32(buf, so + 64)
                yield segname, sect, addr, soff, ssize, flags
        off += size


def is_code(flags):
    return bool(flags & (S_ATTR_PURE_INSTRUCTIONS | S_ATTR_SOME_INSTRUCTIONS))


# ---------- dyld shared cache ----------
class Cache:
    def __init__(self, path):
        self.path = path
        self.f = open(path, 'rb')
        hdr = self.f.read(0x200)
        self.magic = hdr[:16]
        self.mapping_off, self.mapping_count = struct.unpack_from('<II', hdr, 16)
        self.maps = []
        self.f.seek(self.mapping_off)
        raw = self.f.read(32 * self.mapping_count)
        for i in range(self.mapping_count):
            a, s, fo, mx, ip = struct.unpack_from('<QQQII', raw, 32 * i)
            self.maps.append((a, s, fo, mx, ip))
        self.hdr = hdr

    def read(self, addr, size):
        for a, s, fo, mx, ip in self.maps:
            if a <= addr and addr + size <= a + s:
                self.f.seek(fo + addr - a)
                return self.f.read(size)
        return None


def dsc(directory, tally):
    files = sorted(os.path.join(directory, n) for n in os.listdir(directory)
                   if n.startswith('dyld_shared_cache_arm64') and not n.endswith(('.map', '.atlas', '.json')))
    caches = [Cache(p) for p in files]
    main = next(c for c in caches if c.path.endswith(('dyld_shared_cache_arm64e', 'dyld_shared_cache_arm64')))
    # images: imagesOffset/Count at 0x1C0/0x1C4 in newer headers (older at 0x18/0x1C)
    io, ic = struct.unpack_from('<II', main.hdr, 0x1C0)
    if ic == 0:
        io, ic = struct.unpack_from('<II', main.hdr, 0x18)
    main.f.seek(io)
    raw = main.f.read(32 * ic)
    for i in range(ic):
        addr, mt, ino, pathoff, pad = struct.unpack_from('<QQQII', raw, 32 * i)
        main.f.seek(pathoff)
        path = main.f.read(1024).split(b'\0')[0].decode(errors='replace')
        hdr = None
        for c in caches:
            hdr = c.read(addr, 0x8000)
            if hdr:
                break
        if not hdr:
            print('no header for', path, file=sys.stderr)
            continue
        tally.nimages += 1
        for seg, sect, saddr, soff, ssize, flags in macho_sections(hdr, 0):
            if not is_code(flags) or ssize == 0:
                continue
            data = None
            for c in caches:
                data = c.read(saddr, ssize)
                if data:
                    break
            if data is None:
                print('unmapped', path, sect, hex(saddr), file=sys.stderr)
                continue
            tally.scan(path, saddr, data)


# ---------- plain / fat Mach-O files and the fileset kernelcache ----------
def macho_slices(buf):
    magic = struct.unpack_from('>I', buf, 0)[0] if len(buf) >= 4 else 0
    if magic in (0xCAFEBABE, 0xCAFEBABF):
        n = struct.unpack_from('>I', buf, 4)[0]
        wide = magic == 0xCAFEBABF
        for i in range(min(n, 32)):
            if wide:
                ct, st, off, size = struct.unpack_from('>iIQQ', buf, 8 + 32 * i)
            else:
                ct, st, off, size = struct.unpack_from('>iIII', buf, 8 + 20 * i)
            yield ct, st, off
    elif len(buf) >= 8 and struct.unpack_from('<I', buf, 0)[0] == 0xFEEDFACF:
        ct, st = struct.unpack_from('<iI', buf, 4)
        yield ct, st, 0


def scan_macho(name, buf, base, tally, filter_sub=None):
    ct, st = struct.unpack_from('<iI', buf, base + 4)
    if ct != CPU_ARM64:
        return False
    if filter_sub is not None and (st & 0xFFFFFF) != filter_sub:
        return False
    tally.nimages += 1
    for seg, sect, addr, soff, size, flags in macho_sections(buf, base):
        if is_code(flags) and size and soff:
            tally.scan(name, addr, buf[base + soff:base + soff + size])
    return True


def kc(path, tally):
    buf = open(path, 'rb').read()
    magic, cputype, subtype, ftype, ncmds, sizeofcmds = struct.unpack_from('<IiIIII', buf, 0)
    off = 32
    entries = []
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', buf, off)
        if cmd == 0x80000035:  # LC_FILESET_ENTRY
            vmaddr, fileoff, stroff = struct.unpack_from('<QQI', buf, off + 8)
            name = buf[off + stroff:off + size].split(b'\0')[0].decode()
            entries.append((name, fileoff))
        off += size
    print('fileset' if entries else 'not a fileset', len(entries), 'entries, filetype', ftype, 'subtype', hex(subtype), file=sys.stderr)
    if not entries:
        scan_macho(os.path.basename(path), buf, 0, tally)
    for name, fileoff in entries:
        scan_macho(name, buf, fileoff, tally)


def tree(root, tally):
    for d, dirs, files in os.walk(root):
        for n in files:
            p = os.path.join(d, n)
            if os.path.islink(p) or not os.path.isfile(p):
                continue
            try:
                with open(p, 'rb') as f:
                    head = f.read(8)
                    if len(head) < 8 or head[:4] not in (b'\xca\xfe\xba\xbe', b'\xca\xfe\xba\xbf', b'\xcf\xfa\xed\xfe'):
                        continue
                    f.seek(0)
                    buf = f.read()
            except OSError:
                continue
            rel = os.path.relpath(p, root)
            for ct, st, off in macho_slices(buf):
                if ct == CPU_ARM64 and (st & 0xFFFFFF) == 2:
                    scan_macho(rel, buf, off, tally)
                elif ct == CPU_ARM64:
                    tally.total['(arm64 non-e slices)'] += 1


def main():
    mode, src, out = sys.argv[1:4]
    t = Tally()
    {'dsc': dsc, 'kc': kc, 'tree': tree}[mode](src, t)
    json.dump(t.report(), open(out, 'w'), indent=1)
    r = t.report()
    print('images', r['images'], 'words', r['words'])
    for k, v in r['total'].items():
        print(f'{v:>12}  {k}')
    print('ldraa offsets', r['ldraa_offsets'])
    print('rejected as data', r['rejected_as_data'])


if __name__ == '__main__':
    main()
