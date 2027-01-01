#!/usr/bin/env python3
"""Build the debug shell's extra tools for iOS 27 (24B156) and the trust bundle that admits them (docs/ios26-27.md, "B: debug tools").

    python3 scripts/build-devtools-ios.py OWNER_TRUST_IN OUT_DIR

OUT_DIR/root/bin gets, from package/s9tools/:
  s9klog    the kernel's console, live (sysctl debug.s9con, Sdm845UfsProbe.cpp s9LiveStart; klog-watch.sh on the Mac)
  s9sysctl  sysctl(8): names, -a, -w, and -r for raw bytes (debug.s9decmp)
  s9ioreg   the IORegistry (iOS's own ioreg is launch-constrained against our bash)
  s9spin    a target for lldb, signed with get-task-allow
  s9shot    the panel's scanout buffer (sysctl debug.s9fb), for fb-shot.sh
  s9hid     button presses (power, menu, volume) and touches (tap, swipe) into iOS's HID event system
  s9frames  the display's swap ring (sysctl debug.s9swapring): frame intervals since a mark, for scroll measurements
  s9jit     whether JavaScriptCore's JIT runs (hot loops checked against C, kern.s9_pac.traps, the JIT's regions)
  s9nojit   s9jit without dynamic-codesigning: the interpreter's times, for comparison
  s9open    open an app (bundle ID) or a URL, or list the apps (-l), for app tests with no finger on the panel
  s9net     hand Sdm845Wifi's DHCP lease (s9wifi=6, /private/var/s9dev/run/wifi.lease) to configd: route and DNS through s9wl0
  s9als     the SLPI's ambient light (sysctl debug.s9lux) as a HID ALS service for auto-brightness (needs s9slpi=4)
  s9gps     the modem's GPS fix (sysctl debug.s9gps) to locationd through its simulation service (needs s9mss=8)
  s9loc     whether iOS hands out a location (accuracy and distance from a given place only), to check s9gps
  s9cam     a camera for iOS from user space: the front camera's picture (needs s9cam=3 or 4), else a moving test picture (deny-exec=@c runs it as ContinuityCaptureAgent's stand-in)
  s9face    what each version of Apple's face finder (Vision) costs on this phone's processor
  s9log     the live unified log through diagnosticd (LoggingSupport's OSLogEventLiveStream; entitled
            com.apple.private.logging.stream, which diagnosticd checks)
  debugserver  OS_ROOT=<the mounted 24B156 OS volume>: Apple's /usr/libexec/debugserver, re-signed. Run in place it quits
            at once, as its seatbelt profile ("debugserver") denies the process-fork it does at start (m4-ios27-a-fast,
            "Sandbox: debugserver deny(1) process-fork"); this copy has the same entitlements minus seatbelt-profiles, plus
            no-sandbox. It stays arm64e, so the PAC rewriter needs it in its manifest too: run s9-code-ranges.py with
            OUT_DIR/root as one more ROOT and stage the card with CODE_RANGES= that manifest.
The s9 tools are arm64, for iOS 17+, signed ad hoc with 4K pages like build-devroot-ios.py's tools (no-container, no-sandbox, plus each tool's
own entitlements below). OUT_DIR/owner-trust.bundle is OWNER_TRUST_IN (out/devroot-24B156/owner-trust.bundle, so the shell and the
fairplayd stand-in stay admitted) plus one module with these tools' CDHashes; add its SHA-256 to the profile's trust_cache_sha256
and build the payload with --trust-cache it. OUT_DIR/root/bin is what goes into /private/var/s9dev/bin on #30's Data volume (a #30
write: the user's approval first).
"""
import hashlib
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
from pathlib import Path

if len(sys.argv) != 3:
    sys.exit(__doc__)
trust_in, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
board = Path(__file__).resolve().parents[1]
project = next(d for d in board.parents if (d / 'UniXNU').is_dir())
src = board / 'package/s9tools'
BASE = {
    'com.apple.private.security.no-container': True,
    'com.apple.private.security.no-sandbox': True,
}
TOOLS = {
    's9klog': (['s9klog.c'], [], {}),
    's9sysctl': (['s9sysctl.c'], [], {}),
    's9ioreg': (['s9ioreg.c'], ['-framework', 'IOKit', '-framework', 'CoreFoundation'], {}),
    's9log': (['s9log.m'], ['-fobjc-arc', '-framework', 'Foundation'], {'com.apple.private.logging.stream': True}),
    # a target lldb may attach to (m4-ios27-b-dbg: task_for_pid on an ad hoc binary without get-task-allow is refused, 5)
    's9spin': (['s9spin.c'], [], {'get-task-allow': True}),
    # the panel as a PNG (sysctl debug.s9fb; fb-shot.sh on the Mac)
    's9shot': (['s9shot.c'], [], {}),
    # button presses and touches into the HID event system (the lock screen's display wakes on a side-button press)
    's9hid': (['s9hid.c'], ['-framework', 'IOKit', '-framework', 'CoreFoundation'], {'com.apple.private.hid.client.event-dispatch': True,
                                                             'com.apple.private.hid.client.event-dispatch.internal': True}),
    # the display's swap ring: flip, latch, copy and retire times, for frame intervals during a scroll
    's9frames': (['s9frames.c'], [], {}),
    # JavaScriptCore's JIT, tested (M8): JSC enables it only with dynamic-codesigning, which MAP_JIT needs too
    's9jit': (['s9jit.m'], ['-fobjc-arc', '-framework', 'Foundation', '-framework', 'JavaScriptCore', '-framework', 'Security'],
              {'dynamic-codesigning': True}),
    # the same without the entitlement: JSC stays in its interpreter (LLInt), the baseline for s9jit's times
    's9nojit': (['s9jit.m'], ['-fobjc-arc', '-framework', 'Foundation', '-framework', 'JavaScriptCore', '-framework', 'Security'], {}),
    # apps and URLs opened from the shell (FrontBoard's system service, LaunchServices), for app tests with no finger
    's9open': (['s9open.m'], ['-fobjc-arc', '-framework', 'Foundation'],
               {'com.apple.frontboard.launchapplications': True, 'com.apple.springboard.launchapplications': True,
                'com.apple.springboard.opensensitiveurl': True, 'com.apple.private.coreservices.canmaplsdatabase': True,
                'com.apple.lsapplicationworkspace.rebuildappdatabases': True}),
    # the SLPI's ambient light (sysctl debug.s9lux, Sdm845Slpi.cpp) as a HID ambient light service for CoreBrightness's auto-brightness
    's9als': (['s9als.m'], ['-fobjc-arc', '-framework', 'Foundation'],
              {'com.apple.private.hid.client.event-dispatch': True, 'com.apple.private.hid.client.event-dispatch.internal': True,
               'com.apple.private.hid.client.service-protected': True, 'com.apple.private.hid.client.service-protected.internal': True,
               'com.apple.private.hid.client.admin': True}),
    # the modem's GPS fix (sysctl debug.s9gps, Sdm845Slpi.cpp) handed to locationd as simulated locations (CLSimulationManager);
    # -[CLSimulationControllerAdapter listener:shouldAcceptNewConnection:] checks that one entitlement
    's9gps': (['s9gps.m'], ['-fobjc-arc', '-framework', 'Foundation', '-framework', 'CoreLocation'],
              {'com.apple.locationd.simulation': True}),
    # a receiver to check it with: asks for a location as TimeZone.bundle, a system service's location bundle
    's9loc': (['s9loc.m'], ['-fobjc-arc', '-framework', 'Foundation', '-framework', 'CoreLocation'],
              {'com.apple.locationd.effective_bundle': True}),
    # a CMIOExtension camera for cameracaptured, which takes outside cameras as the built-in ones here (kern.hv_vmm_present is 1)
    's9cam': (['s9cam.m', 's9raw.c'], ['-O3', '-fobjc-arc', '-framework', 'Foundation', '-framework', 'CoreMedia', '-framework', 'CoreVideo',
                            '-framework', 'CoreMediaIO', '-framework', 'IOSurface', '-framework', 'CoreGraphics', '-framework', 'ImageIO', f'-Wl,-sectcreate,__TEXT,__info_plist,{src}/s9cam-Info.plist'],
              {'org.unixnu.s9cam.frames': True,   # sysctl debug.s9cam, the driver's frames (s9camera.h)
               # its pixel buffers are IOSurfaces, and the kernel refuses that client without this (cam13, "IOUC ... failed MACF")
               'com.apple.security.iokit-user-client-class': ['IOSurfaceRootUserClient'],
               # CMIOExtension asks tccd whether the caller (cameracaptured) may use the camera before it starts the stream; tccd answers only
               # programs with this one, as ContinuityCaptureAgent itself has (cam14). Apps' own permission stays cameracaptured's to check.
               'com.apple.private.tcc.manager.check-by-audit-token': ['kTCCServiceCamera']}),
    # what each version of Apple's face finder costs here (cam87: half of cameracaptured's processor time)
    's9face': (['s9face.m'], ['-fobjc-arc', '-framework', 'Foundation', '-framework', 'Vision', '-framework', 'CoreGraphics'],
               {'com.apple.security.iokit-user-client-class': ['IOSurfaceRootUserClient']}),   # for its picture buffers
    # Sdm845Wifi's DHCP lease handed to configd (State:/Network/Service/s9wl0), so iOS routes and resolves through s9wl0
    's9net': (['s9net.m'], ['-fobjc-arc', '-framework', 'Foundation'],
              {'com.apple.SystemConfiguration.SCDynamicStore-write-access': True}),
}
sdk = subprocess.check_output(['xcrun', '--sdk', 'iphoneos', '--show-sdk-path'], text=True).strip()
cc = subprocess.check_output(['xcrun', '--sdk', 'iphoneos', '--find', 'clang'], text=True).strip()
bindir = out / 'root/bin'
bindir.mkdir(parents=True, exist_ok=True)
hashes, files = {}, {}
for name, (sources, flags, extra) in TOOLS.items():
    target = bindir / name
    subprocess.run([cc, '-isysroot', sdk, '-target', 'arm64-apple-ios17.0', '-Os', '-Wall', '-Wextra', '-Werror', *flags,
                    '-o', target, *[src / s for s in sources]], check=True)
    ent = out / f'{name}.entitlements.plist'
    ent.write_bytes(plistlib.dumps({**BASE, **extra}))
    subprocess.run(['codesign', '--force', '--sign', '-', '--pagesize', '4096', '--identifier', f'org.unixnu.s9dev.{name}',
                    '--entitlements', ent, target], check=True, capture_output=True)
    detail = subprocess.run(['codesign', '--display', '--verbose=4', target], check=True, capture_output=True, text=True).stderr
    archs = subprocess.run(['lipo', '-archs', target], check=True, capture_output=True, text=True).stdout.strip()
    if archs != 'arm64':
        sys.exit(f'{name}: {archs}, not arm64')
    hashes[f'bin/{name}'] = re.search(r'^CDHash=([0-9a-f]{40})$', detail, re.M)[1]
    files[f'bin/{name}'] = hashlib.sha256(target.read_bytes()).hexdigest()
os_root = os.environ.get('OS_ROOT')
if os_root:
    name, target = 'debugserver', bindir / 'debugserver'
    shutil.copyfile(Path(os_root) / 'usr/libexec/debugserver', target)
    target.chmod(0o755)
    orig = subprocess.run(['codesign', '--display', '--entitlements', '-', '--xml', target], check=True, capture_output=True).stdout
    ent_d = plistlib.loads(orig)
    ent_d.pop('seatbelt-profiles', None)
    ent_d.update(BASE)
    # task ports of other processes (m4-ios27-b-dbg: task_for_pid -> 5 without them); the target still needs get-task-allow
    # unless the kernel lets a platform debugger take any non-platform task
    ent_d.update({'com.apple.system-task-ports.control': True, 'task_for_pid-allow': True})
    ent = out / 'debugserver.entitlements.plist'
    ent.write_bytes(plistlib.dumps(ent_d))
    subprocess.run(['codesign', '--force', '--sign', '-', '--pagesize', '4096', '--identifier', 'com.apple.debugserver',
                    '--entitlements', ent, target], check=True, capture_output=True)
    detail = subprocess.run(['codesign', '--display', '--verbose=4', target], check=True, capture_output=True, text=True).stderr
    hashes[f'bin/{name}'] = re.search(r'^CDHash=([0-9a-f]{40})$', detail, re.M)[1]
    files[f'bin/{name}'] = hashlib.sha256(target.read_bytes()).hexdigest()
subprocess.run([sys.executable, project / 'UniXNU/scripts/trust-append-module.py', trust_in, out / 'owner-trust.bundle',
                *sorted(set(hashes.values()))], check=True)
bundle_sha = hashlib.sha256((out / 'owner-trust.bundle').read_bytes()).hexdigest()
(out / 'report.json').write_text(json.dumps({'trust_in': str(trust_in), 'bundle_sha256': bundle_sha, 'cdhashes': hashes,
                                              'sha256': files}, indent=2) + '\n')
print(f'{bindir}: {len(hashes)} tools signed; {out / "owner-trust.bundle"} sha256 {bundle_sha}')
