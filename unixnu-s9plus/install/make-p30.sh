#!/bin/bash
# A fresh #30 (unixnu) image for a new install, built on the Mac from the IPSW's OS image and this repo's build outputs, in the
# steps this phone's #30 went through one boot at a time (docs/ios26-27.md M4/G5):
#
#   install/make-p30.sh OS_IMG OS_MOUNT OUT_DIR
#
#   OS_IMG    out/root-image/unixnu-os.img (make-unixnu-root-image.py): 24B156's OS container, System volume only
#   OS_MOUNT  24B156's OS image mounted read only (its private/var and staged_system_apps are copied)
#   OUT_DIR   gets p30.img (and the intermediate images, as APFS clones): write p30.img to /dev/block/by-name/unixnu
#
# 1. grow:  the container grown to #30's size (P30_BLOCKS 4 KiB blocks; 5831903 on this phone, from block 9772800 to the
#           last usable block of LUN 0), diskutil apfs resizeContainer
# 2. data:  add-data-volume.py: a Data-role volume filled from OS_MOUNT/private/var (Setup done, the boot-time preferences)
# 3. group: apfs-volume-group.py --set: Data joins the System volume's group (apfs_boot_util mounts Data from it)
# 4. user:  an empty volume named User, role User (usermanagerd's home volume in split mode)
# 5. tools: onto Data: the debug shell and tools (out/devroot-24B156/root, out/devtools-24B156/root) as /private/var/s9dev,
#           the Metal plugin (out/gpu-24B156/root) and the daemon stand-in (out/absentd-24B156) as /private/var/ngpu, the staged system apps as
#           /private/var/staged_system_apps (owned mobile:mobile), and LastSystemVersion set to 24A335 so the first boot
#           runs the migration that installs them; and onto User (mobile's home): Setup marked done
#
# Run it as yourself: every file on Data is then owned by uid 501 (mobile), as on every image that has been booted here (2026-12-13 and
# 2026-12-26, the latter from a fresh clone). With sudo the files keep their owners (root for most of private/var); that has not been tried.
# Nothing here touches the phone.
set -euo pipefail
S=$(cd "$(dirname "$0")/.." && pwd)
OS_IMG=${1:?OS_IMG}; OS_MOUNT=${2:?OS_MOUNT}; OUT=${3:?OUT_DIR}
P30_BLOCKS=${P30_BLOCKS:-5831903}
SCRIPTS=$S/UniXNU-star2qlte/scripts
# The debug shell's tree: build-devroot-ios.py's output (this phone's came from the 21H461 build in out/devroot/root, re-trusted)
DEVROOT=${DEVROOT:-$S/out/devroot-24B156/root}
[ -d "$DEVROOT" ] || [ ! -d "$S/out/devroot/root" ] || DEVROOT=$S/out/devroot/root
ABSENTD=${ABSENTD:-$S/out/absentd-24B156/bin/unixnu-absentd}
DEVTOOLS=${DEVTOOLS:-$S/out/devtools-24B156/root}
GPU=${GPU:-$S/out/gpu-24B156/root}
AUDIO=${AUDIO:-$S/out/audio-24B156/root}   # the sound and haptics plug-in (build-audio-plugin-ios.py); left out if it was not built
WIFI_FW=${WIFI_FW:-$S/out/wifi/fw-put}   # pull-firmware.sh's; without it iOS has no Wi-Fi
[ -x "$OS_MOUNT/sbin/launchd" ] || { echo "$OS_MOUNT is not 24B156's OS volume" >&2; exit 1; }
for d in "$DEVROOT" "$DEVTOOLS" "$GPU" "$ABSENTD"; do [ -e "$d" ] || { echo "missing $d: build it first (INSTALL.md, step 4)" >&2; exit 1; }; done
[ -d "$OS_MOUNT/private/var/staged_system_apps" ] || { echo "no staged_system_apps in $OS_MOUNT" >&2; exit 1; }
mkdir -p "$OUT"
ROOT=0; [ "$(id -u)" = 0 ] && ROOT=1
[ "$ROOT" = 0 ] || echo "note: as root the files keep their owners; no such image has been booted yet" >&2

attach() {   # the image's whole disk, attached without mounting (#30 is a bare APFS container)
	hdiutil attach -nomount -noverify -imagekey diskimage-class=CRawDiskImage "$1" | awk 'NR==1{print $1}'
}
container() {   # the APFS container reference of $1 (/dev/diskN): the container itself, or its physical store
	diskutil apfs list -plist | python3 -c '
import plistlib,sys
store=sys.argv[1].replace("/dev/","")
for c in plistlib.loads(sys.stdin.buffer.read())["Containers"]:
    if c["ContainerReference"]==store or any(s["DeviceIdentifier"]==store for s in c.get("PhysicalStores",[])):
        print(c["ContainerReference"]); break' "$1"
}
volume() {   # the BSD name of container $1's volume with role $2
	diskutil apfs list -plist | python3 -c '
import plistlib,sys
for c in plistlib.loads(sys.stdin.buffer.read())["Containers"]:
    if c["ContainerReference"]==sys.argv[1]:
        for v in c["Volumes"]:
            if sys.argv[2] in v.get("Roles",[]): print(v["DeviceIdentifier"])' "$1" "$2"
}

echo "== 1. grow to $P30_BLOCKS blocks"
rm -f "$OUT/p30-grow.img"
cp -c "$OS_IMG" "$OUT/p30-grow.img"; chmod 644 "$OUT/p30-grow.img"
truncate -s $((P30_BLOCKS * 4096)) "$OUT/p30-grow.img"
dev=$(attach "$OUT/p30-grow.img")
diskutil apfs resizeContainer "$dev" 0
hdiutil detach "$dev" >/dev/null

echo "== 2. the Data volume"
rm -f "$OUT/p30-data.img" "$OUT/p30-data.json"
python3 "$SCRIPTS/add-data-volume.py" "$OUT/p30-grow.img" "$OS_MOUNT" "$OUT/p30-data.img" >/dev/null

echo "== 3. Data joins System's volume group"
rm -f "$OUT/p30-group.img"
python3 "$SCRIPTS/apfs-volume-group.py" "$OUT/p30-data.img" --set "$OUT/p30-group.img"

echo "== 4. the User volume"
rm -f "$OUT/p30-user0.img" "$OUT/p30-user.img"
cp -c "$OUT/p30-group.img" "$OUT/p30-user0.img"; chmod 644 "$OUT/p30-user0.img"
dev=$(attach "$OUT/p30-user0.img")
# CLONE_MAP=1 (off by default, not tried on the phone yet): volumes with APFS clone mapping, for the figures in Settings > iPhone Storage
if [ "${CLONE_MAP:-0}" = 1 ]; then newfs_apfs -A -x -c -v User "$(container "$dev")"
else diskutil apfs addVolume "$(container "$dev")" APFS User -nomount; fi
hdiutil detach "$dev" >/dev/null
python3 "$SCRIPTS/apfs-volume-group.py" "$OUT/p30-user0.img" --role User=2 "$OUT/p30-user.img"

echo "== 5. the tools, the GPU plugin and the apps"
rm -f "$OUT/p30.img"
cp -c "$OUT/p30-user.img" "$OUT/p30.img"; chmod 644 "$OUT/p30.img"
dev=$(attach "$OUT/p30.img")
ref=$(container "$dev"); data=$(volume "$ref" Data)
[ -n "$data" ] || { hdiutil detach "$dev"; echo "no Data volume" >&2; exit 1; }
mnt=$(mktemp -d "${TMPDIR:-/tmp}/p30-data.XXXXXX")   # macOS refuses mount points on external volumes
opts=nobrowse; [ "$ROOT" = 1 ] || opts=nobrowse,noowners
diskutil mount -mountOptions "$opts" -mountPoint "$mnt" "$data" >/dev/null
umnt=
trap '[ -z "$umnt" ] || diskutil unmount "$umnt" >/dev/null 2>&1 || true; diskutil unmount "$mnt" >/dev/null 2>&1 || true; hdiutil detach "$dev" >/dev/null 2>&1 || true' EXIT
mkdir -p "$mnt/s9dev" "$mnt/ngpu"
ditto "$DEVROOT" "$mnt/s9dev"
ditto "$DEVTOOLS" "$mnt/s9dev"
touch "$mnt/s9dev/cam-zoom"   # s9cam does the rear camera's zoom itself, with the telephoto from 2x on
if [ -f "$WIFI_FW/brcmfmac4361-pcie.bin" ]; then ditto "$WIFI_FW" "$mnt/s9dev/firmware"
else echo "warning: no Wi-Fi firmware in $WIFI_FW (install/pull-firmware.sh): iOS won't find the radio" >&2; fi
ditto "$GPU" "$mnt/ngpu"
[ ! -d "$AUDIO/hal" ] || ditto "$AUDIO" "$mnt/ngpu"
# Where the kernel shows SystemOS's /System and /usr as the OS cryptex (cryptexView, Sdm845GpuProbe.cpp): WebKit's helpers are links into it
mkdir -p "$mnt/ngpu/preboot/Cryptexes/OS/System" "$mnt/ngpu/preboot/Cryptexes/OS/usr"
ditto "$ABSENTD" "$mnt/ngpu/bin/unixnu-absentd"   # fairplayd.H2's and lskdd's stand-in (deny-exec)
ditto "$OS_MOUNT/private/var/staged_system_apps" "$mnt/staged_system_apps"
if [ "$ROOT" = 1 ]; then
	chown -R 0:0 "$mnt/s9dev" "$mnt/ngpu"
	chown -R 501:501 "$mnt/staged_system_apps"   # installcoordinationd (mobile) renames them into place
fi
plist=$mnt/mobile/Library/Preferences/com.apple.migration.plist
/usr/libexec/PlistBuddy -c 'Set :LastSystemVersion 24A335' "$plist"
# mobile's home on 24B156 is the User volume, not Data/mobile (docs/ios26-27.md root74/75): Setup Assistant and lockdownd read
# com.apple.purplebuddy there. A fresh User volume has none, so the first boot shows Setup's language picker (fresh1) and apps
# can't open over it. These are UniXNU's seed-data-skip-setup.py preferences, written where 24B156 reads them.
user=$(volume "$ref" User)
umnt=$(mktemp -d "${TMPDIR:-/tmp}/p30-user.XXXXXX")
diskutil mount -mountOptions "$opts" -mountPoint "$umnt" "$user" >/dev/null
python3 - "$umnt" "$ROOT" <<'PY'
import os, plistlib, sys
from pathlib import Path
home, root = Path(sys.argv[1]), sys.argv[2] == '1'
prefs = home / 'Library/Preferences'
prefs.mkdir(parents=True, exist_ok=True)
for d in (home / 'Library', prefs):
    os.chmod(d, 0o755)
values = {
    # Camera's panorama (ACTFramework): it is set up for an iPhone 11's 4032 x 3024 pictures, and would crash on ours
    'com.apple.act': {'ACTFrameWidth': 1280, 'ACTFrameHeight': 720, 'ACTPanoramaSliceWidth': 96, 'ACTPanoramaMaxWidth': 5200},
    'com.apple.purplebuddy': {'SetupDone': True, 'SetupFinishedAllSteps': True, 'SetupVersion': 11, 'daemonizeNeedsToRun': False},
    'com.apple.purplebuddy.notbackedup': {k: False for k in ('ShouldRunDiagnosticsMiniBuddy', 'ShouldRunHSA2MiniBuddy',
        'ShouldRunKeychainSyncMiniBuddy', 'ShouldRunMesaMiniBuddy', 'ShouldRunPaymentMiniBuddy', 'ShouldRunStandardMiniBuddy',
        'SilentICDPUpgrade')},
    'com.apple.managedconfiguration.notbackedup': {'LockdownActivationIndicatesCloudConfigurationAvailable': False},
    # Without this record the keyboard loops for ever while there is no network (AFDictationConnection asks again and again whether
    # offline dictation is installed), so the first Wi-Fi password can hardly be typed (2026-12-26)
    'com.apple.assistant.support': {'Offline Dictation Status': {}},
    'com.apple.springboard': {'FBLaunchWatchdogExceptions': {'com.apple.purplebuddy': 100.0}, 'MCForceShowCloudConfigurationUI': False},
}
for name, v in values.items():
    path = prefs / (name + '.plist')
    data = plistlib.loads(path.read_bytes()) if path.exists() else {}
    data.update(v)
    path.write_bytes(plistlib.dumps(data, fmt=plistlib.FMT_BINARY))
    os.chmod(path, 0o600)
if root:
    for p in [home / 'Library', prefs] + list(prefs.iterdir()):
        os.chown(p, 501, 501)
print('User: Library/Preferences:', ', '.join(sorted(values)))
PY
diskutil unmount "$umnt" >/dev/null; rmdir "$umnt"
echo "Data: s9dev $(du -sm "$mnt/s9dev" | cut -f1) MB, ngpu $(du -sm "$mnt/ngpu" | cut -f1) MB, staged apps" \
	"$(find "$mnt/staged_system_apps" -maxdepth 1 -name '*.app' | wc -l | tr -d ' '), free $(df -m "$mnt" | awk 'NR==2{print $4}') MB"
sync
diskutil unmount "$mnt" >/dev/null; rmdir "$mnt"
hdiutil detach "$dev" >/dev/null
trap - EXIT
shasum -a 256 "$OUT/p30.img" | tee "$OUT/p30.img.sha256"
echo "$OUT/p30.img: write it to /dev/block/by-name/unixnu ($((P30_BLOCKS * 4096)) bytes)"
