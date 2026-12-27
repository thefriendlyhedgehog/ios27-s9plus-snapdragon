#!/usr/bin/env python3
"""Hand the PAC code-range manifest to the kernel: add it to a payload's ADT as /chosen's s9-code-ranges property.

    s9-adt-code-ranges.py ADT MANIFEST [--output OUT]      (default: ADT in place)

profiles/os/ios-27.2.1-24B156/patches/xnu/s9-pac-pagein.patch reads the manifest scripts/s9-code-ranges.py builds
("S9CODER1") from /chosen/memory-map/S9CodeRanges or, as here, from the bytes of /chosen/s9-code-ranges. Upstream
DarwinBoot copies the ADT as it is and only fills the memory-map slots it knows, so a property it doesn't know reaches the
kernel unchanged and the handoff needs no loader change (the ADT can be up to 16 MiB; a manifest is about 280 KB).

ADT format: a node is u32 properties, u32 children, the properties (char name[32], u32 length, the value padded to 4
bytes), then the children. A property already named s9-code-ranges is replaced. The kernel checks the manifest again.
"""
import argparse
import hashlib
import struct
import sys
from pathlib import Path

NAME = b's9-code-ranges'
MAGIC = b'S9CODER1'


def walk(data, offset, visit, depth=0):
    """Parse one node at offset; call visit(node offset, properties) and return the offset after the node."""
    if depth > 64:
        raise ValueError('ADT nested too deep')
    count, children = struct.unpack_from('<II', data, offset)
    start, pos, properties = offset, offset + 8, []
    for _ in range(count):
        name = bytes(data[pos:pos + 32]).split(b'\0')[0]
        length, = struct.unpack_from('<I', data, pos + 32)
        size = length & 0x7fffffff
        properties.append((name, pos, size))
        pos += 36 + (size + 3) // 4 * 4
        if pos > len(data):
            raise ValueError('ADT property runs past the end')
    props_end = pos
    visit(start, properties, props_end)
    for _ in range(children):
        pos = walk(data, pos, visit, depth + 1)
    return pos


def check_manifest(blob):
    if blob[:8] != MAGIC or len(blob) < 32:
        raise SystemExit('not an S9CODER1 manifest (scripts/s9-code-ranges.py)')
    version, files, ranges, excludes, total = struct.unpack_from('<IIIIQ', blob, 8)
    need = 32 + files * 40 + ranges * 8 + excludes * 4
    if version != 1 or total != len(blob) or need > len(blob):
        raise SystemExit(f'manifest header disagrees with its size: version {version}, {total} vs {len(blob)} bytes')
    return files, ranges, excludes


def add(adt, blob):
    data = bytearray(adt)
    chosen = []

    def visit(start, properties, props_end):
        names = {name: (pos, size) for name, pos, size in properties}
        if names.get(b'name') and bytes(data[names[b'name'][0] + 36:][:names[b'name'][1]]).rstrip(b'\0') == b'chosen':
            chosen.append((start, properties, props_end))

    end = walk(data, 0, visit)
    if end != len(data):
        raise SystemExit(f'ADT has {len(data) - end} bytes after its root node')
    if len(chosen) != 1:
        raise SystemExit(f'expected one /chosen node, found {len(chosen)}')
    start, properties, props_end = chosen[0]
    for name, pos, size in properties:
        if name == NAME:
            # Replace: cut the old property out and insert at the same place.
            cut = 36 + (size + 3) // 4 * 4
            del data[pos:pos + cut]
            props_end -= cut
            struct.pack_into('<I', data, start, struct.unpack_from('<I', data, start)[0] - 1)
    value = blob + b'\0' * (-len(blob) % 4)
    prop = NAME.ljust(32, b'\0') + struct.pack('<I', len(blob)) + value
    data[props_end:props_end] = prop
    struct.pack_into('<I', data, start, struct.unpack_from('<I', data, start)[0] + 1)
    # The result has to parse to the same end again.
    if walk(data, 0, lambda *a: None) != len(data):
        raise SystemExit('internal error: the new ADT does not parse')
    return bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('adt', type=Path)
    parser.add_argument('manifest', type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    blob = args.manifest.read_bytes()
    files, ranges, excludes = check_manifest(blob)
    out = add(args.adt.read_bytes(), blob)
    if len(out) > 16 << 20:
        raise SystemExit('the ADT would exceed DarwinBoot\'s 16 MiB limit')
    target = args.output or args.adt
    target.write_bytes(out)
    print(f'{target}: /chosen/s9-code-ranges, {len(blob)} bytes ({files} files, {ranges} ranges, {excludes} excludes), '
          f'manifest sha256 {hashlib.sha256(blob).hexdigest()[:16]}…, ADT {len(out)} bytes', file=sys.stderr)


if __name__ == '__main__':
    main()
