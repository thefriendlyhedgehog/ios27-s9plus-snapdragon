#!/usr/bin/env python3
"""make-data-ramdisk.py OS_MOUNT OUT [--mib N] [--container-mib C] [--build B]: an APFS Data image for the payload's ramdisk.

UniXNU's owner Data mount (CONFIG_XNU_OWNER_DATA_MOUNT, offline-owner-systemos-mount.patch) mounts XNU's memory disk
md0 at /private/var before launchd starts, when RamBlock isn't linked. md0 is the payload's RAMDisk, which DarwinBoot
copies whole (at most 256 MiB). So this is UniXNU's scripts/make-data-seed.py without the packing and growing: an APFS
container with one volume, Data, holding the OS image's private/var (less staged_system_apps, as there), the directories
the first boot expects, Setup marked done, and the framebuffer preferences UniXNU sets.

--partition makes a seed for the UFS Data partition (s9datapart=1, GPT entry unixnu-data) instead: Lineage writes it to
the partition once, and it is kept from boot to boot. A 4 GiB container has metadata about 411 MiB in, past DarwinBoot's limit,
which doesn't apply there.

--container-mib makes the APFS container C MiB and keeps only the image's nonzero beginning in OUT (at most --mib, which
DarwinBoot's 256 MiB limit bounds): the board's Data RAM disk (s9datamib=C, package/Sdm845UfsProbe.cpp) is C MiB of
zeroed kernel memory with OUT copied to its start. APFS keeps nothing at the end of a container. m3-long1: the 192 MiB
volume filled (ENOSPC) within 20 minutes.

The image lives in RAM only, so every boot starts from it again. Build it once and keep it: APFS UUIDs make a new one a
different installation. OS_MOUNT is the OS image attached read-only, e.g.
  hdiutil attach -readonly -nobrowse -mountpoint /tmp/os unixnu-s9plus/out/root-image/unixnu-os.img
"""
import argparse
import os
import plistlib
import shutil
import stat
import subprocess
import tempfile
from pathlib import Path


def merge(mount, home, name, values):
    path = mount / home / 'Library/Preferences' / (name + '.plist')
    path.parent.mkdir(parents=True, exist_ok=True)
    content = plistlib.loads(path.read_bytes()) if path.is_file() else {}
    content.update(values)
    path.write_bytes(plistlib.dumps(content, fmt=plistlib.FMT_BINARY))
    path.chmod(0o644)


def fill(source, mount, build):
    """Fill a mounted, empty Data volume from an OS image's private/var: also add-data-volume.py's, for #30's container."""
    for current, dirs, files in os.walk(source, followlinks=False):
        dirs[:] = [name for name in dirs if name != 'staged_system_apps']
        dest = mount / Path(current).relative_to(source)
        dest.mkdir(exist_ok=True)
        dest.chmod(stat.S_IMODE(Path(current).stat().st_mode))
        for name in list(dirs) + files:
            src, dst = Path(current) / name, dest / name
            if src.is_symlink():
                dst.symlink_to(os.readlink(src))
                if name in dirs:
                    dirs.remove(name)
            elif src.is_file():
                shutil.copy2(src, dst)
    for name in ('keybags', 'mobile/tmp', 'tmp', 'run', 'containers/Bundle',
                 'containers/Data/System', 'containers/Shared/SystemGroup', 'containers/Temp', 'cores'):
        (mount / name).mkdir(parents=True, exist_ok=True)
    (mount / 'tmp').chmod(0o1777)
    merge(mount, 'mobile', 'com.apple.purplebuddy', dict(SetupDone=True,
          SetupFinishedAllSteps=True, SetupVersion=11, daemonizeNeedsToRun=False))
    merge(mount, 'mobile', 'com.apple.migration', dict(LastSystemVersion=build,
          DMUserDataDisposition=dict(SyntheticDidUpgrade=False, buildVersion=build)))
    for home in ('root', 'mobile'):
        for name in ('backboardd', '.GlobalPreferences'):
            merge(mount, home, name, dict(CAEnableDeepFramebuffer=False,
                  CAEnableFramebufferCompression=False, CAEnableIOSurfaceCompression=False))
    # m3-long5: SpringBoard waits on chronod, which waits through ActivityKit on liveactivitiesd, which traps in
    # SessionSyncEngine on every start. Disabled, its services don't exist and the call fails at once.
    disabled = mount / 'db/com.apple.xpc.launchd/disabled.plist'
    disabled.parent.mkdir(parents=True, exist_ok=True)
    jobs = plistlib.loads(disabled.read_bytes()) if disabled.is_file() else {}
    jobs['com.apple.liveactivitiesd'] = True
    disabled.write_bytes(plistlib.dumps(jobs))
    disabled.chmod(0o644)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('os_mount', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--mib', type=int, default=192, help='image size (DarwinBoot takes at most 256 MiB)')
    parser.add_argument('--container-mib', type=int, help='APFS container size; OUT keeps only its nonzero beginning')
    parser.add_argument('--build', default='21H461')
    parser.add_argument('--partition', action='store_true',
                        help='a seed for the UFS Data partition (s9datapart=1), written from Lineage, not a payload ramdisk: '
                             '--mib may then be up to --container-mib (no DarwinBoot limit)')
    args = parser.parse_args()
    source = args.os_mount / 'private/var'
    if not (args.os_mount / 'sbin/launchd').is_file() or not source.is_dir():
        parser.error('not an IPSW OS volume')
    if args.output.exists():
        parser.error('refuse to overwrite an existing Data image')
    if not 32 <= args.mib <= (4096 if args.partition else 256):
        parser.error('--mib must be in 32..256 (32..4096 with --partition)')
    container = args.container_mib or args.mib
    if container < args.mib or container > 4096:
        parser.error('--container-mib must be in --mib..4096')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='data-', dir=args.output.parent) as td:
        work = Path(td)
        raw = work / 'data.cdr'
        subprocess.run(['hdiutil', 'create', '-size', f'{container}m', '-layout', 'NONE', '-fs', 'APFS',
                        '-volname', 'Data', '-type', 'UDTO', raw], check=True)
        # macOS refuses a mount point on an external volume (hdiutil: Permission denied), so mount under TMPDIR
        mount = Path(tempfile.mkdtemp(prefix='data-mount-'))
        attached = plistlib.loads(subprocess.check_output(['hdiutil', 'attach', '-nobrowse', '-owners', 'off',
                                                           '-mountpoint', mount, '-plist', raw]))
        device = attached['system-entities'][0]['dev-entry']
        try:
            fill(source, mount, args.build)
            info = plistlib.loads(subprocess.check_output(['diskutil', 'info', '-plist', str(mount)]))
            print('Data volume UUID', info.get('VolumeUUID'), 'used', info.get('VolumeAllocationBlockSize'))
        finally:
            subprocess.run(['hdiutil', 'detach', device], check=True)
            mount.rmdir()
        if container != args.mib:
            # Keep the nonzero beginning, rounded up to 1 MiB; refuse if it doesn't fit in --mib
            last = 0
            with open(raw, 'rb') as f:
                block = 0
                while chunk := f.read(1 << 20):
                    for i in range(0, len(chunk), 4096):
                        if chunk[i:i + 4096].strip(b'\0'):
                            last = block + i // 4096 + 1
                    block += len(chunk) // 4096
            keep = -(-last * 4096 // (1 << 20)) * (1 << 20)
            print(f'container {container} MiB, nonzero up to block {last}, keeping {keep >> 20} MiB')
            if keep > args.mib << 20:
                raise SystemExit(f'the nonzero part ({keep >> 20} MiB) is larger than --mib {args.mib}')
            os.truncate(raw, keep)
        raw.replace(args.output)
    print(args.output, args.output.stat().st_size, 'bytes')


if __name__ == '__main__':
    main()
