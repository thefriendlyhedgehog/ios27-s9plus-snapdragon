#!/usr/bin/env python3
"""The root for XNU on UFS: iOS 27.2.1's (24B156) OS and SystemOS volumes, as raw APFS containers for GPT partitions.

    make-unixnu-root-image.py [OUT]      (default: unixnu-s9plus/out/root-image; macOS only, needs hdiutil)

Reads the board's IPSW (the OS profile's [ipsw] url) with HTTP range requests (UniXNU's scripts/unixnu/ipsw.py): the OS image
and the Cryptex1,SystemOS image, checked against the profile's sha256 pins when it has them, into OUT/ipsw/. Each is attached
read-only without mounting, and the APFS container of its raw disk (the OS disk's one GPT partition, the SystemOS disk as it is)
is copied out, zero padded to 1 MiB:

    OUT/unixnu-systemos.img  for disk0s31: the OS cryptex (the dyld shared cache), sealed
    OUT/unixnu-os.img        for disk0s30, the root container (System; Data and User are added to it later)
    OUT/unixnu-root.json     sizes, sha256s, volume UUIDs, and the partition layout below

Sdm845UfsBlock publishes LUN 0, and IOGUIDPartitionScheme its partitions, so each container gets a partition of its own, of GPT
type APFS (7C3457EF-0000-11AA-AA11-00306543ECAC): that's the Content Hint AppleAPFSContainerScheme matches.

The layout since 2026-11-28 (README.md, "The unixnu partitions"): after userdata, from block 8264448 to the last usable block
15604702 of LUN 0, 4096 bytes each. #31 comes first, the size of its image; #30 takes the rest, so its container has room for
Data and User (grow the image to the partition with diskutil apfs resizeContainer before writing it). The script checks that
both fit and writes the sgdisk commands into the report. Nothing here touches the phone.
"""
import hashlib
import json
import math
import plistlib
import re
import struct
import subprocess
import sys
import time
import tomllib
import urllib.request
import uuid
import zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve()
S9 = HERE.parents[3]
UNIXNU = S9 / 'UniXNU'
sys.path.insert(0, str(UNIXNU / 'scripts'))
from unixnu.ipsw import RangeFile, decrypt_aea  # noqa: E402

PROFILE = UNIXNU / 'profiles/os/ios-27.2.1-24B156/profile.toml'
MIB = 1 << 20
CHUNK, WORKERS = 32 * MIB, 6
SECTOR = 4096
# The range of LUN 0 for #31 and #30: after userdata (#29 ends at 8264447), to the last usable block (re-layout of 2026-11-28)
FIRST, LAST = 8264448, 15604702
APFS_TYPE = '7C3457EF-0000-11AA-AA11-00306543ECAC'
# The images, by BuildManifest component, and their partitions, in LUN 0's order: #31, then #30, which takes the rest
PARTS = [('Cryptex1,SystemOS', 'unixnu-systemos.img', 31, 'unixnu-sysos'), ('OS', 'unixnu-os.img', 30, 'unixnu')]
# Small companions, kept for the payload and later root checks: trust caches and root hashes (IM4P)
EXTRAS = ['StaticTrustCache', 'SystemVolume', 'Cryptex1,SystemTrustCache', 'Cryptex1,SystemVolume']


def identity(manifest, ipsw):
    for item in manifest['BuildIdentities']:
        info = item['Info']
        if (info['DeviceClass'] == ipsw['device_class'] and info['RestoreBehavior'] == 'Erase'
                and int(item['ApChipID'], 16) == ipsw['chip_id'] and int(item['ApBoardID'], 16) == ipsw['board_id']):
            return item['Manifest']
    raise SystemExit(f'no Erase identity for {ipsw["device_class"]}')


def sha256(path):
    digest = hashlib.sha256()
    with path.open('rb') as handle:
        while chunk := handle.read(8 * MIB):
            digest.update(chunk)
    return digest.hexdigest()


class SteadyRangeFile(RangeFile):
    """RangeFile, retrying any failure of a block (Apple's CDN drops connections: http.client.IncompleteRead,
    which RangeFile's own retry, on OSError, doesn't catch)."""

    def _block(self, index):
        for attempt in range(8):
            try:
                return super()._block(index)
            except Exception:  # noqa: BLE001
                self.cache.pop(index, None)
                if attempt == 7:
                    raise
                time.sleep(2 ** min(attempt, 5))


def get_range(url, start, end):
    """Bytes start..end (inclusive) of url, retried."""
    for attempt in range(8):
        try:
            request = urllib.request.Request(url, headers={'Range': f'bytes={start}-{end}'})
            with urllib.request.urlopen(request, timeout=120) as response:
                data = response.read()
            if len(data) == end - start + 1:
                return data
        except Exception:  # noqa: BLE001
            if attempt == 7:
                raise
        time.sleep(2 ** min(attempt, 5))
    raise SystemExit(f'short range {start}-{end} of {url}')


def fetch_stored(url, archive, info, partial):
    """A stored (uncompressed) member, straight from its bytes in the IPSW: CHUNK-sized ranges, WORKERS at
    a time, written in order, so a later run resumes from the partial file's length."""
    archive.fp.seek(info.header_offset)
    local = archive.fp.read(30)
    if local[:4] != b'PK\3\4':
        raise SystemExit(f'{info.filename}: no local header')
    name_len, extra_len = struct.unpack_from('<HH', local, 26)
    base = info.header_offset + 30 + name_len + extra_len
    have = partial.stat().st_size // CHUNK * CHUNK if partial.is_file() else 0
    with partial.open('r+b' if partial.is_file() else 'wb') as target:
        target.truncate(have)
        target.seek(have)
        starts = list(range(have, info.file_size, CHUNK))
        with ThreadPoolExecutor(WORKERS) as pool:
            for at in range(0, len(starts), WORKERS):
                batch = starts[at:at + WORKERS]
                ranges = [(base + s, base + min(s + CHUNK, info.file_size) - 1) for s in batch]
                for data in pool.map(lambda r: get_range(url, *r), ranges):
                    target.write(data)
                target.flush()
                print(f'  {info.filename}: {min(batch[-1] + CHUNK, info.file_size) >> 20} of {info.file_size >> 20} MiB',
                      flush=True)


def member(url, archive, cache, name, pin=None):
    """A member in cache/ under its own name, fetched unless it's there with its size (and pin)."""
    path = cache / Path(name).name
    info = archive.getinfo(name)
    record = path.with_suffix(path.suffix + '.sha256')
    if path.is_file() and path.stat().st_size == info.file_size:
        known = record.read_text().strip() if record.is_file() else sha256(path)
        if pin is None or known == pin:
            record.write_text(known + '\n')
            return path
        path.unlink()
    print(f'fetching {name} ({info.file_size >> 20} MiB)', flush=True)
    partial = path.with_suffix(path.suffix + '.partial')
    if info.compress_type == zipfile.ZIP_STORED:
        fetch_stored(url, archive, info, partial)
    else:
        with archive.open(name) as source, partial.open('wb') as target:
            while chunk := source.read(CHUNK):
                target.write(chunk)
    known = sha256(partial)
    if partial.stat().st_size != info.file_size or (pin and known != pin):
        partial.unlink()
        raise SystemExit(f'{name}: incomplete, or not the pinned sha256 {pin} (got {known})')
    partial.rename(path)
    record.write_text(known + '\n')
    return path


def plain(dmg, name):
    """The disk image itself: 24B156 ships its OS and SystemOS images AEA encrypted (.dmg.aea), which hdiutil can't attach.
    UniXNU's decrypt_aea fetches the key with the ipsw tool (brew install blacktop/tap/ipsw) and decrypts beside it with
    macOS /usr/bin/aea; it reads the archive's identity from <name>.aea.json, written here from member()'s sha256."""
    if dmg.suffix != '.aea':
        return dmg
    record = dmg.with_suffix(dmg.suffix + '.json')
    if not record.is_file():
        known = dmg.with_suffix(dmg.suffix + '.sha256').read_text().strip()
        record.write_text(json.dumps({'member': name, 'sha256': known}, indent=2) + '\n')
    return decrypt_aea(dmg)


def attach(dmg):
    """Attached read-only, not mounted: the whole-disk device."""
    out = subprocess.run(['hdiutil', 'attach', '-nomount', '-readonly', '-noverify', '-noautofsck', str(dmg)],
                         capture_output=True, text=True, check=True).stdout
    disks = re.findall(r'^(/dev/disk\d+)\s', out, re.M)
    if not disks:
        raise SystemExit(f'{dmg.name}: no disk device in hdiutil output:\n{out}')
    return disks[0]


def volumes(device):
    """The APFS volumes of the container on device's whole disk, from diskutil."""
    data = plistlib.loads(subprocess.run(['diskutil', 'apfs', 'list', '-plist'], capture_output=True, check=True).stdout)
    for container in data.get('Containers', []):
        stores = [store['DeviceIdentifier'] for store in container.get('PhysicalStores', [])]
        if Path(device).name in stores or any(s.startswith(Path(device).name + 's') for s in stores):
            # The plist has no seal state; the text listing does, a "Sealed:" line a volume, in order
            text = subprocess.run(['diskutil', 'apfs', 'list', container['ContainerReference']],
                                  capture_output=True, text=True, check=True).stdout
            sealed = re.findall(r'^\s*Sealed:\s*(\S+)', text, re.M)
            listed = container.get('Volumes', [])
            return [{'name': v.get('Name'), 'uuid': v.get('APFSVolumeUUID'), 'roles': v.get('Roles', []),
                     'sealed': sealed[i] if len(sealed) == len(listed) else None, 'bsd': v.get('DeviceIdentifier')}
                    for i, v in enumerate(listed)]
    return []


def container_extent(dmg, head, size):
    """Where the APFS container is on the raw disk: (offset, bytes). The SystemOS disk is the container itself;
    the OS disk has a GPT of 512-byte LBAs with one APFS partition at LBA 34 (byte 17408). A 4096-byte-sector
    partition can't carry that GPT, so the container comes out on its own."""
    if head[32:36] == b'NXSB':
        return 0, size
    if head[512:520] != b'EFI PART':
        raise SystemExit(f'{dmg.name}: its raw disk is neither an APFS container nor a GPT disk')
    entries_lba, count, entry_size = struct.unpack_from('<QII', head, 512 + 72)
    found = []
    for index in range(count):
        entry = head[entries_lba * 512 + index * entry_size:][:entry_size]
        if uuid.UUID(bytes_le=entry[:16]) == uuid.UUID(APFS_TYPE):
            first, last = struct.unpack_from('<QQ', entry, 32)
            found.append((first * 512, (last - first + 1) * 512))
    if len(found) != 1:
        raise SystemExit(f'{dmg.name}: {len(found)} APFS partitions in its GPT, expected one')
    return found[0]


def raw_image(dmg, image):
    """The APFS container of dmg's raw disk into image, zero padded to 1 MiB; returns its facts."""
    info = plistlib.loads(subprocess.run(['hdiutil', 'imageinfo', '-plist', str(dmg)], capture_output=True, check=True).stdout)
    disk_bytes = info['Size Information']['Total Bytes']
    device = attach(dmg)
    try:
        found = volumes(device)
        digest = hashlib.sha256()
        partial = image.with_suffix('.partial')
        with open(device.replace('/dev/disk', '/dev/rdisk'), 'rb', buffering=0) as source, partial.open('wb') as target:
            offset, size = container_extent(dmg, source.read(MIB), disk_bytes)
            source.seek(offset)
            done = 0
            while done < size:
                data = source.read(min(8 * MIB, size - done))
                if not data:
                    raise SystemExit(f'{dmg.name}: short read at {offset + done} of {disk_bytes}')
                if done == 0:
                    head = data[:4096]
                target.write(data)
                digest.update(data)
                done += len(data)
            padded = math.ceil(size / MIB) * MIB
            pad = bytes(padded - size)
            target.write(pad)
            digest.update(pad)
    finally:
        subprocess.run(['hdiutil', 'detach', device], capture_output=True)
    block, blocks = struct.unpack_from('<IQ', head, 36)
    container_uuid = head[72:88]
    if head[32:36] != b'NXSB' or block != SECTOR or block * blocks > size:
        partial.unlink()
        raise SystemExit(f'{dmg.name}: no APFS container of {SECTOR}-byte blocks at byte {offset} '
                         f'(block size {block}, {blocks} blocks, {size} bytes)')
    partial.rename(image)
    return {'raw_disk_bytes': disk_bytes, 'container_offset': offset, 'container_bytes': size,
            'image_bytes': padded, 'image_mib': padded // MIB, 'sha256': digest.hexdigest(),
            'apfs_block_size': block, 'apfs_block_count': blocks,
            'container_uuid': str(uuid.UUID(bytes=container_uuid)).upper(), 'volumes': found}


def main():
    if sys.platform != 'darwin':
        raise SystemExit('macOS only: the disk images are read through hdiutil')
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else S9 / 'unixnu-s9plus/out/root-image'
    cache = out / 'ipsw'
    cache.mkdir(parents=True, exist_ok=True)
    profile = tomllib.loads(PROFILE.read_text())
    ipsw = profile['ipsw']
    pins = ipsw.get('sha256', {})
    archive = zipfile.ZipFile(SteadyRangeFile(ipsw['url'], block=CHUNK))
    manifest = plistlib.loads(archive.read('BuildManifest.plist'))
    if manifest['ProductBuildVersion'] != ipsw['build'] or ipsw['product'] not in manifest['SupportedProductTypes']:
        raise SystemExit(f'not the {ipsw["build"]} IPSW for {ipsw["product"]}')
    parts = identity(manifest, ipsw)
    extras = {c: member(ipsw['url'], archive, cache, parts[c]['Info']['Path']).name for c in EXTRAS}
    report = {'ipsw': ipsw['url'], 'build': ipsw['build'], 'companions': extras, 'images': [], 'partitions': []}
    for component, name, _, _ in PARTS:
        path = parts[component]['Info']['Path']
        dmg = plain(member(ipsw['url'], archive, cache, path, pins.get(Path(path).name)), path)
        image = out / name
        print(f'{component}: {dmg.name} -> {image.name}', flush=True)
        facts = raw_image(dmg, image)
        report['images'].append({'component': component, 'source': dmg.name, 'source_sha256': sha256(dmg),
                                 'image': name, **facts})
        print(f'  {facts["image_bytes"]} bytes ({facts["image_mib"]} MiB), sha256 {facts["sha256"]}', flush=True)
        for volume in facts['volumes']:
            print(f'  volume {volume["name"]} {volume["uuid"]} roles {volume["roles"]} sealed {volume["sealed"]}')

    # The partitions from FIRST: #31 the size of its image, #30 the rest of the range (its container grows into it)
    capacity = (LAST - FIRST + 1) * SECTOR
    start = FIRST
    for (_, name, number, label), facts in zip(PARTS, report['images']):
        sectors = facts['image_bytes'] // SECTOR
        if number == 30:
            if start + sectors - 1 > LAST:
                raise SystemExit(f'the images do not fit the unixnu range ({capacity} bytes)')
            sectors = LAST - start + 1
        report['partitions'].append({'number': number, 'name': label, 'type': APFS_TYPE, 'first': start,
                                     'last': start + sectors - 1, 'sectors': sectors, 'image': name,
                                     'image_sha256': facts['sha256'], 'image_mib': facts['image_mib']})
        start += sectors
    used = (start - FIRST) * SECTOR
    report['unixnu_range'] = {'first': FIRST, 'last': LAST, 'sector_bytes': SECTOR, 'bytes': capacity}
    report['used_bytes'], report['free_after'] = used, {'first': start, 'last': LAST, 'bytes': capacity - used}
    if used > capacity:
        raise SystemExit(f'the images ({used} bytes) do not fit the unixnu range ({capacity} bytes)')
    report['fits'] = True
    report['sgdisk'] = [f'sgdisk --new={p["number"]}:{p["first"]}:{p["last"]} --typecode={p["number"]}:{APFS_TYPE} '
                        f'--change-name={p["number"]}:{p["name"]} /dev/block/sda' for p in report['partitions']]
    (out / 'unixnu-root.json').write_text(json.dumps(report, indent=2) + '\n')
    print(f'fits: {used} of {capacity} bytes ({used / 2**30:.2f} of {capacity / 2**30:.2f} GiB); '
          f'{(capacity - used) / 2**30:.2f} GiB free after sector {start - 1}')
    for line in report['sgdisk']:
        print(line)
    print(out / 'unixnu-root.json')


if __name__ == '__main__':
    main()
