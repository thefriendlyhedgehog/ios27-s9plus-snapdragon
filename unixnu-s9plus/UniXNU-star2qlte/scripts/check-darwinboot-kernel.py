#!/usr/bin/env python3
"""Check a kernel the way DarwinBoot will, before it goes to the phone: check-darwinboot-kernel.py KERNEL [ADT]

A refusal in DarwinBoot happens before ExitBootServices, so RtLogDxe's watchdog isn't armed and the phone sits on UniXNU's
screen until someone holds Power and Volume Down (m3-ios27-boot1, 2026-11-23: the fileset was arm64e, its native kernel
arm64). This is a line-for-line copy of UniXNU/drivers/DarwinBoot/DarwinBootPkg/Driver/DarwinBoot.c's ParseKernelHeader,
ParseKernel and the size checks before them (KERNEL_LIMIT, WINDOW_SIZE, MAX_SEGMENTS), and of AdtNode's structure checks for
the ADT. Keep it in step with DarwinBoot.c. Exit status 0 when DarwinBoot would accept both.
"""
import struct
import sys
from pathlib import Path

SIZE_2MB, SIZE_16MB, SIZE_256MB = 2 << 20, 16 << 20, 256 << 20
WINDOW_SIZE, KERNEL_LIMIT, MAX_SEGMENTS, PAGE_MASK = SIZE_256MB, SIZE_256MB, 64, 0xfff
U64MAX = (1 << 64) - 1


class Refused(Exception):
    pass


def u32(d, o):
    return struct.unpack_from('<I', d, o)[0]


def u64(d, o):
    return struct.unpack_from('<Q', d, o)[0]


def header(d, size, h):
    if (h > size or size - h < 32 or u32(d, h) != 0xfeedfacf or u32(d, h + 4) != 0x100000c or
            (u32(d, h + 8) & 0xffffff) not in (0, 2) or (u32(d, h + 12) != 2 and (h != 0 or u32(d, h + 12) != 12))):
        raise Refused(f'header at {h:#x}: EFI_UNSUPPORTED (magic, cputype, cpusubtype {u32(d, h + 8):#x} or filetype)')
    if u32(d, h + 20) > size - h - 32:
        raise Refused('sizeofcmds past the end')
    segs, entry = [], None
    end, off = h + 32 + u32(d, h + 20), h + 32
    for _ in range(u32(d, h + 16)):
        if end - off < 8:
            raise Refused('load commands run out')
        cmd, length = u32(d, off), u32(d, off + 4)
        if length < 8 or length & 7 or length > end - off:
            raise Refused(f'load command {cmd:#x} length {length}')
        if cmd == 0x19:
            if length < 72 or u32(d, off + 64) > (length - 72) // 80 or len(segs) == MAX_SEGMENTS:
                raise Refused('segment command')
            if u64(d, off + 32):
                s = dict(addr=u64(d, off + 24), size=u64(d, off + 32), fileoff=u64(d, off + 40), filesize=u64(d, off + 48),
                         prot=u32(d, off + 60), name=d[off + 8:off + 24].rstrip(b'\0').decode())
                if (s['size'] > WINDOW_SIZE or s['addr'] > U64MAX - s['size'] or s['filesize'] > s['size'] or
                        s['fileoff'] > size or s['filesize'] > size - s['fileoff']):
                    raise Refused(f'segment {s["name"]} bounds')
                segs.append(s)
        elif cmd == 5:
            if entry is not None or length != 288 or u32(d, off + 8) != 6 or u32(d, off + 12) != 68:
                raise Refused('LC_UNIXTHREAD')
            entry = u64(d, off + 272)
        off += length
    if off != end or entry is None or not segs:
        raise Refused('no entry or no segments')
    base = min(s['addr'] for s in segs)
    top = max(s['addr'] + s['size'] for s in segs)
    executable = any(entry >= s['addr'] and entry - s['addr'] < s['filesize'] and s['prot'] & 4 for s in segs)
    for i, s in enumerate(segs):
        for o in segs[:i]:
            if s['addr'] < o['addr'] + o['size'] and o['addr'] < s['addr'] + s['size']:
                raise Refused(f'segments {o["name"]} and {s["name"]} overlap')
    if not executable or entry & 3 or base & PAGE_MASK or base > U64MAX - WINDOW_SIZE or top - base > WINDOW_SIZE - SIZE_2MB:
        raise Refused(f'entry {entry:#x} not executable, or the image spans {top - base:#x} (limit {WINDOW_SIZE - SIZE_2MB:#x})')
    return dict(segs=segs, entry=entry, base=base, end=top)


def kernel(d):
    size = len(d)
    if size > KERNEL_LIMIT:
        raise Refused(f'{size} bytes, over KERNEL_LIMIT')
    k = header(d, size, 0)
    if u32(d, 12) != 12:
        return k
    off, end, found = 32, 32 + u32(d, 20), False
    while off < end:
        length = u32(d, off + 4)
        if u32(d, off) == 0x80000035:
            if length < 40:
                raise Refused('fileset entry length')
            name = u32(d, off + 24)
            if name < 32 or name >= length:
                raise Refused('fileset entry name')
            label = d[off + name:off + length].split(b'\0')[0]
            if name + len(label) == length:
                raise Refused('fileset entry name unterminated')
            h = u64(d, off + 16)
            if h > size or size - h < 32 or h & 7:
                raise Refused(f'{label}: header offset')
            if not any(h >= p['fileoff'] and h - p['fileoff'] <= p['filesize'] and 32 <= p['filesize'] - (h - p['fileoff'])
                       and u64(d, off + 8) == p['addr'] + h - p['fileoff'] for p in k['segs']):
                raise Refused(f'{label.decode()}: header not loaded at its VA')
            if label == b'com.apple.kernel':
                if found or u32(d, h + 12) != 2 or u32(d, h + 8) != u32(d, 8) or not u32(d, h + 24) & 0x80000000:
                    raise Refused(f'com.apple.kernel: filetype {u32(d, h + 12)}, cpusubtype {u32(d, h + 8):#x} against the '
                                  f'collection\'s {u32(d, 8):#x}, flags {u32(d, h + 24):#x} (needs MH_DYLIB_IN_CACHE)')
                found = True
                m = header(d, size, h)
                if m['entry'] != k['entry']:
                    raise Refused('native entry differs from the collection entry')
                for c in m['segs']:
                    if not any(c['addr'] >= p['addr'] and c['addr'] - p['addr'] <= p['size'] and
                               c['size'] <= p['size'] - (c['addr'] - p['addr']) and not (c['prot'] & ~p['prot']) and
                               (c['filesize'] == 0 or (c['addr'] - p['addr'] <= p['filesize'] and
                                                       c['filesize'] <= p['filesize'] - (c['addr'] - p['addr']) and
                                                       c['fileoff'] == p['fileoff'] + c['addr'] - p['addr']))
                               for p in k['segs']):
                        raise Refused(f'native segment {c["name"]} not inside a collection segment')
        off += length
    if not found:
        raise Refused('no com.apple.kernel entry')
    return k


def adt(d, off=0, depth=0):
    if depth > 64 or len(d) - off < 8:
        raise Refused('ADT node')
    props, children = u32(d, off), u32(d, off + 4)
    off += 8
    if props > (len(d) - off) // 36:
        raise Refused('ADT property count')
    for _ in range(props):
        if len(d) - off < 36 or 0 not in d[off:off + 32]:
            raise Refused('ADT property name')
        length = u32(d, off + 32)
        off += 36
        if length > len(d) - off:
            raise Refused('ADT property length')
        off += (length & 0x7fffffff) + 3 & ~3
    for _ in range(children):
        off = adt(d, off, depth + 1)
    return off


def main():
    if len(sys.argv) not in (2, 3):
        raise SystemExit(__doc__)
    data = Path(sys.argv[1]).read_bytes()
    try:
        k = kernel(data)
        print(f'kernel accepted: {len(k["segs"])} segments, {k["base"]:#x}-{k["end"]:#x} ({(k["end"] - k["base"]) >> 20} MiB), '
              f'entry {k["entry"]:#x}')
        if len(sys.argv) == 3:
            tree = Path(sys.argv[2]).read_bytes()
            if len(tree) > SIZE_16MB or adt(tree) != len(tree):
                raise Refused('ADT size or trailing bytes')
            print(f'ADT accepted: {len(tree)} bytes')
    except Refused as error:
        raise SystemExit(f'DarwinBoot would refuse: {error}')


if __name__ == '__main__':
    main()
