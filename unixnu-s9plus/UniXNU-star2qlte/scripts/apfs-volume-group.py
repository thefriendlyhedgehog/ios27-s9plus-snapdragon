#!/usr/bin/env python3
"""apfs-volume-group.py IMAGE [--set OUT | --role NAME=ROLE OUT]: show, or set, the volume group of an APFS container image's
System and Data volumes, or the role of one volume.

24B156's apfs_boot_util mounts Data from the root device's volume group (get_volume_from_volume_group; m4-ios27-root19), and
diskutil won't add a Data volume to the group of #30's System volume (-69624, "Unable to add a new APFS Volume"). A volume
group is the same apfs_volume_group_id in both volume superblocks (Apple File System Reference, apfs_superblock_t), so this
reads the container's latest checkpoint, follows its object map to each volume superblock, and prints role, features,
group and inode numbering.

  --set OUT   a copy of IMAGE (APFS clone, cp -c) with both volume superblocks given one new group UUID, their
              checksums redone, and nothing else changed. Refused unless there is exactly one System and one Data volume,
              neither is in a group yet, and their inode numbers can't collide: the System volume's in the system
              range (APFS_FEATURE_VOLGRP_SYSTEM_INO_SPACE, inodes from 0x0fffffff00000000) and the Data volume's below it.
  --role NAME=ROLE OUT   a copy of IMAGE with the role of the one volume named NAME set to ROLE (a number, e.g. 2 for User,
              which diskutil has no letter for; m4-ios27-root24), its checksum redone, nothing else changed. Refused
              unless that volume has no role yet and no other volume has ROLE.
Read the image as data: run with python3 -I.
"""
import argparse
import os
import struct
import subprocess
import sys
import uuid

OBJECT_TYPE_NX_SUPERBLOCK, OBJECT_TYPE_BTREE, OBJECT_TYPE_BTREE_NODE, OBJECT_TYPE_OMAP, OBJECT_TYPE_FS = 1, 2, 3, 0xb, 0xd
ROLES = {0: 'none', 1: 'System', 2: 'User', 4: 'Recovery', 8: 'VM', 0x10: 'Preboot', 0x20: 'Installer', 0x40: 'Data',
         0x80: 'Baseband', 0xc0: 'Update', 0x100: 'xART', 0x140: 'Hardware', 0x180: 'Backup', 0x1c0: 'Sidecar',
         0x200: 'Enterprise', 0x240: 'Prelogin'}
FEATURE_VOLGRP_SYSTEM_INO_SPACE = 0x20
SYSTEM_OBJ_ID_MARK = 0x0fffffff00000000
# apfs_superblock_t offsets
SB_FEATURES, SB_NEXT_OBJ_ID, SB_UUID, SB_VOLNAME, SB_ROLE, SB_GROUP = 0x28, 0xb0, 0xf0, 0x2c0, 0x3c4, 0x3f0


def fletcher64(block):
    """The object checksum of an APFS block: Fletcher-64 over everything after the 8-byte checksum field."""
    words = struct.unpack_from(f'<{(len(block) - 8) // 4}I', block, 8)
    lo = hi = 0
    for w in words:
        lo = (lo + w) % 0xffffffff
        hi = (hi + lo) % 0xffffffff
    c1 = 0xffffffff - ((lo + hi) % 0xffffffff)
    c2 = 0xffffffff - ((lo + c1) % 0xffffffff)
    return struct.pack('<II', c1, c2)


class Image:
    def __init__(self, path):
        self.f = open(path, 'rb')
        head = self.f.read(4096)
        if head[32:36] != b'NXSB':
            raise SystemExit('not an APFS container (no NXSB at block 0)')
        self.bs = struct.unpack_from('<I', head, 36)[0]

    def block(self, n):
        self.f.seek(n * self.bs)
        b = self.f.read(self.bs)
        if len(b) != self.bs:
            raise SystemExit(f'block {n} past the end')
        return b

    def valid(self, b):
        return fletcher64(b) == b[:8]

    def latest_nx(self):
        """The checkpoint's newest valid container superblock (block 0 can be an older copy)."""
        head = self.block(0)
        desc_base, desc_blocks = struct.unpack_from('<Q', head, 0x70)[0], struct.unpack_from('<I', head, 0x68)[0] & 0x7fffffff
        best = (struct.unpack_from('<Q', head, 16)[0], 0, head)
        for i in range(desc_blocks):
            b = self.block(desc_base + i)
            if b[32:36] == b'NXSB' and self.valid(b) and (struct.unpack_from('<I', b, 24)[0] & 0xffff) == OBJECT_TYPE_NX_SUPERBLOCK:
                xid = struct.unpack_from('<Q', b, 16)[0]
                if xid > best[0]:
                    best = (xid, desc_base + i, b)
        return best

    def omap_lookup(self, omap_paddr, oid, xid):
        """Physical address of virtual object oid at the newest version <= xid, through an omap's B-tree."""
        om = self.block(omap_paddr)
        tree = struct.unpack_from('<Q', om, 0x30)[0]
        node = self.block(tree)
        best = None
        while True:
            flags, level, nkeys = struct.unpack_from('<HHI', node, 0x20)
            toc_off, toc_len = struct.unpack_from('<HH', node, 0x28)
            toc = 0x38 + toc_off
            keys = 0x38 + toc_off + toc_len
            vals_end = self.bs - (40 if flags & 1 else 0)   # root nodes end with btree_info_t
            entries = []
            for i in range(nkeys):
                if flags & 4:   # fixed-size keys and values (omap): toc of (k.off, v.off)
                    koff, voff = struct.unpack_from('<HH', node, toc + 4 * i)
                else:
                    koff, _, voff, _ = struct.unpack_from('<HHHH', node, toc + 8 * i)
                k_oid, k_xid = struct.unpack_from('<QQ', node, keys + koff)
                entries.append((k_oid, k_xid, vals_end - voff))
            if level == 0:
                for k_oid, k_xid, v in entries:
                    if k_oid == oid and k_xid <= xid and (best is None or k_xid > best[0]):
                        best = (k_xid, struct.unpack_from('<IIQ', node, v)[2])
                return best[1] if best else None
            child = None
            for k_oid, k_xid, v in entries:
                if (k_oid, k_xid) <= (oid, xid):
                    child = struct.unpack_from('<Q', node, v)[0]
            if child is None:
                return None
            node = self.block(self.omap_lookup_child(child))

    def omap_lookup_child(self, child):
        return child   # omap B-trees are physical: child pointers are block numbers


def volumes(img):
    xid, at, nx = img.latest_nx()
    omap = struct.unpack_from('<Q', nx, 0xa0)[0]
    max_fs = struct.unpack_from('<I', nx, 0xb4)[0]
    out = []
    for i in range(max_fs):
        fs_oid = struct.unpack_from('<Q', nx, 0xb8 + 8 * i)[0]
        if not fs_oid:
            continue
        paddr = img.omap_lookup(omap, fs_oid, xid)
        sb = img.block(paddr)
        if sb[32:36] != b'APSB' or not img.valid(sb):
            raise SystemExit(f'volume {i}: no valid APSB at block {paddr}')
        role = struct.unpack_from('<H', sb, SB_ROLE)[0]
        out.append(dict(index=i, oid=fs_oid, paddr=paddr, name=sb[SB_VOLNAME:SB_VOLNAME + 256].split(b'\0')[0].decode(),
                        role=ROLES.get(role, hex(role)), features=struct.unpack_from('<Q', sb, SB_FEATURES)[0],
                        next_obj_id=struct.unpack_from('<Q', sb, SB_NEXT_OBJ_ID)[0],
                        uuid=str(uuid.UUID(bytes=sb[SB_UUID:SB_UUID + 16])).upper(),
                        group=str(uuid.UUID(bytes=sb[SB_GROUP:SB_GROUP + 16])).upper()))
    return xid, out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('image')
    parser.add_argument('--set', metavar='OUT')
    parser.add_argument('--role', nargs=2, metavar=('NAME=ROLE', 'OUT'))
    args = parser.parse_args()
    img = Image(args.image)
    xid, vols = volumes(img)
    print(f'container: block size {img.bs}, checkpoint xid {xid}')
    for v in vols:
        ino = 'system range' if v['features'] & FEATURE_VOLGRP_SYSTEM_INO_SPACE else 'normal'
        print(f"  {v['index']}: {v['name']} role {v['role']} uuid {v['uuid']} group {v['group']} features {v['features']:#x} "
              f"({ino} inodes) next_obj_id {v['next_obj_id']:#x}, superblock at block {v['paddr']}")
    if args.role:
        spec, out = args.role
        name, role = spec.split('=', 1)
        role = int(role, 0)
        target = [v for v in vols if v['name'] == name]
        if len(target) != 1:
            raise SystemExit(f'need exactly one volume named {name}')
        target = target[0]
        if target['role'] != 'none':
            raise SystemExit(f'{name} already has role {target["role"]}')
        if any(v['role'] == ROLES.get(role, hex(role)) for v in vols):
            raise SystemExit(f'a volume already has role {role:#x}')
        if os.path.exists(out):
            raise SystemExit('refuse to overwrite ' + out)
        subprocess.run(['cp', '-c', args.image, out], check=True)
        os.chmod(out, 0o644)
        with open(out, 'r+b') as f:
            f.seek(target['paddr'] * img.bs)
            b = bytearray(f.read(img.bs))
            struct.pack_into('<H', b, SB_ROLE, role)
            b[:8] = fletcher64(bytes(b))
            f.seek(target['paddr'] * img.bs)
            f.write(b)
        _, check = volumes(Image(out))
        got = [v for v in check if v['uuid'] == target['uuid']][0]
        if got['role'] != ROLES.get(role, hex(role)):
            raise SystemExit('the role did not take')
        print(f'{out}: {name} now has role {got["role"]} (block {target["paddr"]})')
        return
    if not args.set:
        return
    system = [v for v in vols if v['role'] == 'System']
    data = [v for v in vols if v['role'] == 'Data']
    if len(system) != 1 or len(data) != 1:
        raise SystemExit('need exactly one System and one Data volume')
    system, data = system[0], data[0]
    nil = '00000000-0000-0000-0000-000000000000'
    if system['group'] != nil or data['group'] != nil:
        raise SystemExit('a volume is already in a group')
    if not system['features'] & FEATURE_VOLGRP_SYSTEM_INO_SPACE and system['next_obj_id'] < SYSTEM_OBJ_ID_MARK:
        raise SystemExit('the System volume\'s inodes are not in the system range: grouping could collide with Data\'s')
    if data['next_obj_id'] >= SYSTEM_OBJ_ID_MARK:
        raise SystemExit('the Data volume\'s inodes reach the system range')
    if os.path.exists(args.set):
        raise SystemExit('refuse to overwrite ' + args.set)
    group = uuid.uuid4()
    subprocess.run(['cp', '-c', args.image, args.set], check=True)
    os.chmod(args.set, 0o644)
    with open(args.set, 'r+b') as f:
        for v in (system, data):
            f.seek(v['paddr'] * img.bs)
            b = bytearray(f.read(img.bs))
            b[SB_GROUP:SB_GROUP + 16] = group.bytes
            b[:8] = fletcher64(bytes(b))
            f.seek(v['paddr'] * img.bs)
            f.write(b)
    print(f'{args.set}: group {str(group).upper()} on {system["name"]} and {data["name"]} (blocks {system["paddr"]}, {data["paddr"]})')
    _, check = volumes(Image(args.set))
    if len({v['group'] for v in check if v['role'] in ('System', 'Data')}) != 1:
        raise SystemExit('the groups do not match after the change')


if __name__ == '__main__':
    main()
