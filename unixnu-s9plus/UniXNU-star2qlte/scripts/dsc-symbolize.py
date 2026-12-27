#!/usr/bin/env python3
"""dsc-symbolize.py CACHE_DIR SLIDE ADDR...: name the shared-cache addresses an s9trap line prints.

CACHE_DIR is System/Library/Caches/com.apple.dyld on the SystemOS image (attached read-only), holding
dyld_shared_cache_arm64, its subcaches and .symbols. SLIDE is the s9trap line's slide; each ADDR is a slid address
(PC, LR or a frame). Prints the dylib and the nearest symbol at or below the unslid address, from the dylib's own
symbol table (exports) and the .symbols file (locals). No ipsw or dyld_shared_cache_util needed.
"""
import bisect
import mmap
import struct
import sys
from pathlib import Path


class Cache:
    def __init__(self, directory):
        self.symbol_starts = {}   # image header: its symbols' addresses, for name()
        self.files = []        # (address, size, file data, file offset)
        main = None
        for path in sorted(directory.glob('dyld_shared_cache_arm64*')):
            if path.suffix in ('.map', '.atlas'):
                continue
            with open(path, 'rb') as f:
                data = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
            if data[:7] != b'dyld_v1':
                continue
            if path.name in ('dyld_shared_cache_arm64', 'dyld_shared_cache_arm64e'):
                main = data
            if path.name.endswith('.symbols'):
                self.symbols = data
                continue
            offset, count = struct.unpack_from('<II', data, 0x10)
            for i in range(count):
                address, size, fileoff, _, _ = struct.unpack_from('<QQQII', data, offset + 32 * i)
                self.files.append((address, size, data, fileoff))
        self.files.sort(key=lambda m: m[0])
        self.base = struct.unpack_from('<Q', main, 0xe0)[0]
        offset, count = struct.unpack_from('<II', main, 0x1c0)
        if not count:
            offset, count = struct.unpack_from('<II', main, 0x18)
        self.images = []
        for i in range(count):
            address, _, _, name = struct.unpack_from('<QQQI', main, offset + 32 * i)
            self.images.append((address, main[name:main.find(b'\0', name)].decode()))
        self.images.sort()
        self.starts = [a for a, _ in self.images]
        self.symbol_cache = {}

    def read(self, address, size):
        for start, length, data, fileoff in self.files:
            if start <= address < start + length:
                return data[fileoff + address - start:fileoff + address - start + size]
        raise KeyError(hex(address))

    def cstring(self, data, offset):
        return bytes(data[offset:data.find(b'\0', offset)]).decode(errors='replace')

    def image_symbols(self, header):
        if header in self.symbol_cache:
            return self.symbol_cache[header]
        found = []
        _, _, _, _, ncmds, sizeofcmds, _, _ = struct.unpack('<IiiIIIII', self.read(header, 32))
        commands = self.read(header + 32, sizeofcmds)
        linkedit = symtab = None
        position = 0
        for _ in range(ncmds):
            cmd, size = struct.unpack_from('<II', commands, position)
            if cmd == 0x19 and commands[position + 8:position + 24].rstrip(b'\0') == b'__LINKEDIT':
                vmaddr, _, fileoff = struct.unpack_from('<QQQ', commands, position + 24)
                linkedit = (vmaddr, fileoff)
            elif cmd == 0x2:
                symtab = struct.unpack_from('<IIII', commands, position + 8)
            position += size
        if linkedit and symtab:
            symoff, nsyms, stroff, strsize = symtab
            nlists = self.read(linkedit[0] + symoff - linkedit[1], 16 * nsyms)
            strings = self.read(linkedit[0] + stroff - linkedit[1], strsize)
            for i in range(nsyms):
                strx, ntype, sect, _, value = struct.unpack_from('<IBBHQ', nlists, 16 * i)
                if sect and not ntype & 0xe0 and value:
                    found.append((value, self.cstring(strings, strx)))
        # locals from .symbols: entries keyed by the dylib's offset from the cache base
        data = getattr(self, 'symbols', None)
        if data:
            offset = struct.unpack_from('<Q', data, 0x48)[0]
            nlist_off, _, str_off, _, entries_off, entries_count = struct.unpack_from('<IIIIII', data, offset)
            for i in range(entries_count):
                dylib, start, count = struct.unpack_from('<QII', data, offset + entries_off + 16 * i)
                if dylib != header - self.base:
                    continue
                for j in range(start, start + count):
                    strx, ntype, sect, _, value = struct.unpack_from('<IBBHQ', data, offset + nlist_off + 16 * j)
                    if sect and not ntype & 0xe0 and value:
                        found.append((value, self.cstring(data, offset + str_off + strx)))
        found.sort()
        self.symbol_cache[header] = found
        return found

    def name(self, address):
        i = bisect.bisect_right(self.starts, address) - 1
        if i < 0:
            return 'not in the cache'
        header, path = self.images[i]
        symbols = self.image_symbols(header)
        if header not in self.symbol_starts:
            self.symbol_starts[header] = [v for v, _ in symbols]
        j = bisect.bisect_right(self.symbol_starts[header], address) - 1
        where = f'{symbols[j][1]} + {address - symbols[j][0]:#x}' if j >= 0 else f'+{address - header:#x}'
        return f'{path.rsplit("/", 1)[-1]}: {where}'


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    cache = Cache(Path(sys.argv[1]))
    slide = int(sys.argv[2], 16)
    for text in sys.argv[3:]:
        address = int(text, 16)
        if not address:
            continue
        unslid = address - slide
        try:
            print(f'{address:#x} ({unslid:#x}) {cache.name(unslid)}')
        except KeyError:
            print(f'{address:#x} ({unslid:#x}) not mapped in the cache')


if __name__ == '__main__':
    main()
