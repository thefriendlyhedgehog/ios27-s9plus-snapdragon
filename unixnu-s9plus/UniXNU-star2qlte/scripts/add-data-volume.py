#!/usr/bin/env python3
"""add-data-volume.py ORIG OS_MOUNT OUT [--build B]: #30's APFS container with a Data volume added, for iOS 27 (m4-ios27-root18).

24B156's launchd mounts Data itself ("mount -P 2"): it takes the boot container (the root's, on #30) and looks there for the
volume with the Data role. So this adds one to a copy of #30, on the Mac:
  ORIG      the copy of #30 read from the phone (unixnu-s9plus/out/root-copy/orig-24B156.img), never changed
  OS_MOUNT  24B156's os.dmg attached read only, for its private/var
  OUT       the new image: an APFS clone of ORIG (cp -c) with the volume added
The clone is attached without mounting anything; diskutil adds a volume with role D (Data) to its container, and only that
volume is mounted (nobrowse) and filled as make-data-ramdisk.py fills a RAM Data volume (fill()). The System volume is never
mounted. After detaching, the System volume's APFS facts (diskutil apfs list) must be what they were in ORIG, and the changed
4 KiB blocks are counted: those are what a write to #30 would change (docs/ios26-27.md, "Plan: a Data volume in #30's container").

Ownership: as a normal user, every file copied in is stored as uid 501 (mobile), as data-put.sh notes. Run as root (sudo), the
volume is mounted with ownership honoured and each file gets its source's owner and group. Nothing here touches the phone.
"""
import argparse
import json
import os
import plistlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import importlib.util  # noqa: E402
spec = importlib.util.spec_from_file_location('make_data_ramdisk', Path(__file__).resolve().parent / 'make-data-ramdisk.py')
mdr = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mdr)

B = 4096


def plist(*cmd):
    return plistlib.loads(subprocess.check_output(cmd))


def containers():
    return plist('diskutil', 'apfs', 'list', '-plist')['Containers']


def container_on(store):
    """The APFS container whose physical store is the attached image's device."""
    for c in containers():
        if any(s['DeviceIdentifier'] == store for s in c.get('PhysicalStores', [])):
            return c
    raise SystemExit(f'no APFS container on {store}')


def facts(c):
    """What must not change in the container's other volumes: every field diskutil reports for them."""
    return {v['APFSVolumeUUID']: {k: v.get(k) for k in sorted(v) if k not in ('DeviceIdentifier', 'MountedSnapshots')}
            for v in c['Volumes']}


def attach(image):
    """#30 holds a bare APFS container (no partition map): the image's whole disk is the container's physical store."""
    out = plist('hdiutil', 'attach', '-nomount', '-noverify', '-imagekey', 'diskimage-class=CRawDiskImage', '-plist', str(image))
    whole = min((e['dev-entry'] for e in out['system-entities']), key=len)
    return whole, whole.replace('/dev/', '')


def mounted_from(prefix):
    return [line for line in subprocess.check_output(['mount'], text=True).splitlines() if line.startswith('/dev/' + prefix + 's')]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('orig', type=Path)
    parser.add_argument('os_mount', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--build', default='24B156')
    args = parser.parse_args()
    source = args.os_mount / 'private/var'
    if not (args.os_mount / 'sbin/launchd').is_file() or not source.is_dir():
        parser.error('not an IPSW OS volume')
    if args.output.exists():
        parser.error('refuse to overwrite ' + str(args.output))
    root = os.geteuid() == 0
    if not root:
        print('warning: not root, so every file on the new Data volume will be owned by uid 501 (mobile)', file=sys.stderr)

    # The original's facts, attached read only
    whole, store = attach(args.orig)
    try:
        before = container_on(store)
        if mounted_from(before['ContainerReference']):
            raise SystemExit('something of the original container got mounted')
        if any('Data' in v.get('Roles', []) for v in before['Volumes']):
            raise SystemExit('the original already has a Data volume')
        free_before = before['CapacityFree']
        old = facts(before)
    finally:
        subprocess.run(['hdiutil', 'detach', whole], check=True, stdout=subprocess.DEVNULL)

    subprocess.run(['cp', '-c', str(args.orig), str(args.output)], check=True)
    args.output.chmod(0o644)   # the clone keeps ORIG's mode, and hdiutil attaches a read-only file read only
    whole, store = attach(args.output)
    try:
        c = container_on(store)
        ref = c['ContainerReference']
        # Not in a volume group: 24B156's apfs_boot_util needs Data in the root's group (m4-ios27-root19), but
        # "-groupWith <System>" fails here (-69624). apfs-volume-group.py --set groups the output afterwards.
        # CLONE_MAP=1: with APFS clone mapping (newfs_apfs -x -c, undocumented), which iOS's spaceattributiond wants (HANDOFF, "iPhone Storage")
        if os.environ.get('CLONE_MAP') == '1':
            subprocess.run(['newfs_apfs', '-A', '-x', '-c', '-v', 'Data', '-R', 'd', ref], check=True)
        else:
            subprocess.run(['diskutil', 'apfs', 'addVolume', ref, 'APFS', 'Data', '-role', 'D', '-nomount'], check=True)
        c = container_on(store)
        data = [v for v in c['Volumes'] if 'Data' in v.get('Roles', [])]
        if len(data) != 1:
            raise SystemExit(f'expected one Data volume, found {len(data)}')
        data = data[0]
        mount = Path(tempfile.mkdtemp(prefix='root-data-'))   # under TMPDIR: macOS refuses mount points on external volumes
        options = 'nobrowse' if root else 'nobrowse,noowners'
        subprocess.run(['diskutil', 'mount', '-mountOptions', options, '-mountPoint', str(mount), data['DeviceIdentifier']],
                       check=True)
        try:
            mdr.fill(source, mount, args.build)
            for junk in ('.fseventsd', '.Spotlight-V100', '.Trashes', '.TemporaryItems'):
                p = mount / junk
                if p.is_dir() and not (source / junk).exists():
                    shutil.rmtree(p, ignore_errors=True)
            if root:
                for current, dirs, files in os.walk(source, followlinks=False):
                    rel = Path(current).relative_to(source)
                    for name in [''] + dirs + files:
                        src = Path(current) / name if name else Path(current)
                        dst = mount / rel / name if name else mount / rel
                        if os.path.lexists(dst):
                            st = os.lstat(src)
                            os.lchown(dst, st.st_uid, st.st_gid)
            subprocess.run(['sync'], check=True)
        finally:
            subprocess.run(['diskutil', 'unmount', str(mount)], check=True, stdout=subprocess.DEVNULL)
            mount.rmdir()
        c = container_on(store)
        if [line for line in mounted_from(ref)]:
            raise SystemExit('a volume of the new container is still mounted')
        new = facts(c)
        data_uuid = data['APFSVolumeUUID']
        changed_volumes = [u for u in old if old[u] != new.get(u)]
        free_after = c['CapacityFree']
    finally:
        subprocess.run(['hdiutil', 'detach', whole], check=True, stdout=subprocess.DEVNULL)
    if changed_volumes:
        for u in changed_volumes:
            print('changed:', u, {k: (old[u].get(k), new[u].get(k)) for k in old[u] if old[u].get(k) != new[u].get(k)})
        raise SystemExit('the existing volumes changed; ' + str(args.output) + ' is not to be written')

    # The 4 KiB blocks that differ: what a write to #30 would change
    changed, at = [], 0
    with open(args.orig, 'rb') as a, open(args.output, 'rb') as b:
        while True:
            x, y = a.read(B * 256), b.read(B * 256)
            if not x:
                break
            if x != y:
                changed += [at + i for i in range(len(x) // B) if x[i * B:(i + 1) * B] != y[i * B:(i + 1) * B]]
            at += len(x) // B
    report = dict(orig=str(args.orig), output=str(args.output), data_volume_uuid=data_uuid, owners='source' if root else 'uid 501',
                  free_before=free_before, free_after=free_after, changed_blocks=len(changed),
                  changed_bytes=len(changed) * B, first=changed[0] if changed else None, last=changed[-1] if changed else None)
    args.output.with_suffix('.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
