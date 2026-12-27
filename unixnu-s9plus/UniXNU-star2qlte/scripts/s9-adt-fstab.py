#!/usr/bin/env python3
"""Give a payload's ADT iOS's /filesystems/fstab: the System and Data entries of 24B156's own DeviceTree.

    s9-adt-fstab.py ADT [--output OUT]      (default: ADT in place)

iOS 27's libignition (in dyld) mounts Preboot itself. It asks apfs for the device with role 0x10 (fsctl APFSIOC on "/") and
for its mount point from the vfs.generic.apfs.edt_fstab sysctl, which apfs fills from the device tree's /filesystems/fstab.
UniXNU's ADT has no /filesystems node (scripts/unixnu/devicetree.py writes only defaults, options, product and buttons), so
card.sh adds it here, as s9-adt-code-ranges.py adds /chosen/s9-code-ranges.

The values are those of Firmware/all_flash/DeviceTree.n104ap.im4p (24B156), byte for byte: strings NUL-terminated, numbers
u32, system-vol's vol.fs_mntopts empty. Only the volumes this phone has: no xART, Baseband-Data, Update or Hardware, so
max_fs_entries is 3. An existing /filesystems node is replaced.
"""
import argparse
import struct
import sys
from pathlib import Path


def prop(name, value):
    if isinstance(value, int):
        raw = struct.pack('<I', value)
    elif isinstance(value, str):
        raw = value.encode() + b'\0'
    else:
        raw = bytes(value)
    return name.encode().ljust(32, b'\0') + struct.pack('<I', len(raw)) + raw + b'\0' * (-len(raw) % 4)


def node(properties, children=()):
    return struct.pack('<II', len(properties), len(children)) + b''.join(prop(k, v) for k, v in properties) + b''.join(children)


def volume(name, fs_file, mntopts, mntorder, fs_name, passno, role, fs_type):
    return node([('name', name), ('vol.fs_file', fs_file), ('vol.fs_mntopts', mntopts), ('vol.fs_mntorder', mntorder),
                 ('vol.fs_name', fs_name), ('vol.fs_passno', passno), ('vol.fs_role', role), ('vol.fs_type', fs_type)])


# No preboot-vol: #30's container has no Preboot volume, and 24B156's apfs kext (DT_get_fstab_entries, 0xfffffff00a04c064)
# tolerates a missing volume only for the Data role. For any other role it cuts the table at that entry, so a Preboot entry
# ahead of Data left edt_fstab with the System entry alone, and "mount -P 2" never mounted Data (m4-ios27-root21). Nothing
# needs Preboot while libignition is skipped (XNU_OWNER_CACHE_STARTUP).
# DoNotUseSEP: this phone has no SEP and its Data volume is unencrypted. 24B156's apfs kext (0xfffffff00a02d040) panics
# "unencrypted data volume is not allowed" on mounting an unencrypted Data-role volume unless /filesystems has DoNotUseSEP,
# with which it logs "insecure boot is enabled" (m4-ios27-root22; UniXNU's e5 hit the same, docs/devices/e5.md r247c).
FILESYSTEMS = node([('name', 'filesystems'), ('e-apfs', 1), ('DoNotUseSEP', 1)], [
    node([('name', 'fstab'), ('max_fs_entries', 2), ('os_env_type', 1)], [
        volume('system-vol', '/', b'', 0, 'System', 1, 0x1, 'ro'),
        volume('data-vol', '/private/var', 'nosuid,nodev', 3, 'Data', 2, 0x40, 'rw'),
    ]),
])


def parse(data, offset, depth=0):
    """(end offset, name) of the node at offset."""
    if depth > 64:
        raise SystemExit('ADT nested too deep')
    count, children = struct.unpack_from('<II', data, offset)
    pos, name = offset + 8, b''
    for _ in range(count):
        key = bytes(data[pos:pos + 32]).split(b'\0')[0]
        size = struct.unpack_from('<I', data, pos + 32)[0] & 0x7fffffff
        if key == b'name':
            name = bytes(data[pos + 36:pos + 36 + size]).rstrip(b'\0')
        pos += 36 + (size + 3) // 4 * 4
        if pos > len(data):
            raise SystemExit('ADT property runs past the end')
    child_spans = []
    for _ in range(children):
        start = pos
        pos, child, _ = parse(data, pos, depth + 1)
        child_spans.append((child, start, pos))
    return pos, name, child_spans


def add(adt):
    data = bytearray(adt)
    end, name, children = parse(data, 0)
    if end != len(data) or name != b'device-tree':
        raise SystemExit('not an ADT with one device-tree root')
    for child, start, stop in reversed(children):
        if child == b'filesystems':
            del data[start:stop]
            struct.pack_into('<I', data, 4, struct.unpack_from('<I', data, 4)[0] - 1)
    data += FILESYSTEMS
    struct.pack_into('<I', data, 4, struct.unpack_from('<I', data, 4)[0] + 1)
    if parse(data, 0)[0] != len(data):
        raise SystemExit('internal error: the new ADT does not parse')
    return bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('adt', type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    out = add(args.adt.read_bytes())
    target = args.output or args.adt
    target.write_bytes(out)
    print(f'{target}: /filesystems/fstab (system-vol, data-vol), ADT {len(out)} bytes', file=sys.stderr)


if __name__ == '__main__':
    main()
