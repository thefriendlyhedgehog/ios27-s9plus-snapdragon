#!/usr/bin/env python3
"""Build the S9+ board units (package/Sdm845UfsProbe.cpp and the rest) into build/sdm845-ufs-probe/libSdm845UfsProbe.a.

The same method as UniXNU's scripts/build-arm-driver.py: the compile command of XNU's own
IOPlatformExpert.cpp (its compile record from the kernel's bootstrap pass) with the source and
output swapped, so the probe builds against this kernel's headers and flags. Listed in board.toml
[kernel] archives as build-sdm845-ufs-probe.py --fileset (the iOS 27 fileset kernel): the UFS, touch, USB-probe, buttons,
thermal, battery and Wi-Fi units, the USB gadget (Sdm845Dwc3, bound to 24B156's AppleUSBXDCI by package/usb-xdci-24B156.json),
plus package/Sdm845FilesetStubs.cpp for the GPU probe, which has no 24B156 binding. star2qlte-ios27_defconfig force-loads the
archive (CONFIG_XNU_EXTRA_LD_ARCHIVES). Then build-sdm845-ufs-block-bindings.py --audit package/sdm845-storage-audit-24B156.json
binds Sdm845UfsBlock to 24B156's IOBlockStorageDevice.
"""
import json
import shutil
from pathlib import Path
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
out = ROOT / 'build/sdm845-ufs-probe'
out.mkdir(parents=True, exist_ok=True)
# IOStorageFamily's public headers, for Sdm845UfsBlock (UniXNU's prepare-storage-headers.py)
headers = ROOT / 'build/storage-abi/include'
if not (headers / 'IOKit/storage/IOBlockStorageDevice.h').exists():
    subprocess.run([sys.executable, ROOT / 'scripts/prepare-storage-headers.py'], check=True)
record = json.loads((ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/IOPlatformExpert.cpo.json')
                    .read_text().strip().rstrip(','))
objects = []
FILESET = '--fileset' in sys.argv[1:]
# M6 (docs/ios26-27.md): --gpu adds the GPU probe (package/Sdm845GpuProbe.cpp) with its Adreno closure and the staged
# accelerator, bound to 24B156's IOAcceleratorES (package/ioaccelerator-base-abi-24B156.json, scripts/audit-ioaccelerator-fileset.py).
# Without it Sdm845FilesetStubs.cpp's GPU stub stands in, as before.
GPU = '--gpu' in sys.argv[1:]
# Only the iOS 27 fileset kernel is built (--fileset). The iPadOS 17 (21H461) path, with the Adreno closure, the 21H461 USB gadget
# and the native prelink's bindings, was removed on 2026-11-28; git history keeps it.
if not FILESET:
    raise SystemExit('build-sdm845-ufs-probe.py: only --fileset (iOS 27.2.1, 24B156) is built now')
includes = []


def compile_unit(source, destination, record, check=True, extra=()):
    name = destination.stem
    arguments, command, index = record['arguments'], [], 0
    while index < len(arguments):
        value = arguments[index]
        if value == record['file']:
            command.append(str(source))
        elif value == '-o':
            command.extend(['-o', str(destination)])
            index += 1
        elif value == '-Xclang' and arguments[index + 1].startswith('-W'):
            index += 1
        elif not value.startswith('-W'):
            command.append(value)
        index += 1
    # The warning set of build-arm-driver.py, which XNU's own headers need
    command += ['-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-c99-designator', '-Wno-reorder-init-list',
                '-Wno-deprecated-enum-enum-conversion', '-Wno-unnecessary-virtual-specifier', '-mgeneral-regs-only',
                '-I', str(ROOT / '.cache/xnu-work/osfmk'), '-I', str(headers)] + includes + list(extra)
    destination.parent.mkdir(parents=True, exist_ok=True)
    (destination.parent / f'{name}.compile-command.json').write_text(json.dumps(command, indent=2) + '\n')
    result = subprocess.run(command, cwd=record['directory'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    (destination.parent / f'{name}.compile.log').write_text(result.stdout)
    if result.returncode:
        if check:
            raise SystemExit(result.stdout[-3500:])
        return False
    magic, cpu, subtype, kind = struct.unpack_from('<4I', destination.read_bytes())
    if (magic, cpu, subtype, kind) != (0xfeedfacf, 0x100000c, 0, 1):
        raise SystemExit(f'{destination.name} is not an arm64 object')
    return True



def symbols(obj, *flags):
    listing = subprocess.run(['xcrun', 'nm', '-j', *flags, str(obj)], capture_output=True, text=True, check=True).stdout
    return set(listing.split())


def gpu_closure(extra, llvm):
    """The GPU probe, the Adreno740 units it reaches, the firmware and the staged accelerator (M6), as the 21H461 build did
    (git history before 858511b), bound to 24B156.

    Adreno740 and its kits come from the S9+ project's UniXNU checkout, built from a copy with this board's patches
    (package/NativeAdreno-*.patch, in name order). Every unit is compiled, but only the objects Sdm845GpuProbe's symbols reach
    are kept, as a linker would take them from an ordinary archive (this one is force-loaded).

    The accelerator (NativeAdrenoAccelerator.cpp, the IOAcceleratorES subclass Metal's discovery matches) is built as UniXNU's
    build-adreno740-accelerator.py does: its static initializer leaves __mod_init_func and is exported, so the probe runs it once
    IOGPUFamily has loaded. Its base's constructor and destructor are reached through trampolines (a fileset moves our text and
    keeps the kexts at their kernelcache addresses); the metaclass, which only data names, stays absolute."""
    project = next((d for d in [ROOT, *ROOT.parents] if (d / 'unixnu-s9plus').is_dir() and (d / 'UniXNU/drivers/Adreno740').is_dir()), None)
    if project is None:
        raise SystemExit('the S9+ project (unixnu-s9plus and UniXNU/drivers/Adreno740) is not above ' + str(ROOT))
    adreno = out / 'adreno-src'
    shutil.rmtree(adreno, ignore_errors=True)
    shutil.copytree(project / 'UniXNU/drivers/Adreno740', adreno, ignore=shutil.ignore_patterns('.git', 'tests'))
    kit_dirs = {name: out / f'{name}-src' for name in ('ArmSmmu4K', 'AdrenoPM4', 'AdrenoFirmware')}
    for name, copy in kit_dirs.items():
        shutil.rmtree(copy, ignore_errors=True)
        shutil.copytree(project / 'UniXNU/kits' / name, copy, ignore=shutil.ignore_patterns('.git', 'test_*'))
    # Not NativeAdreno-xnu10-gpu-role.patch: it stands in for task_get_gpu_role, which xnu-10002 lacks and 12377 has.
    for patch in sorted((ROOT / 'kits/star2qlte').glob('NativeAdreno-*.patch')):
        if 'xnu10' not in patch.name:
            subprocess.run(['patch', '-p1', '--forward', '-s', '-d', str(adreno), '-i', str(patch)], check=True)
    for name, copy in kit_dirs.items():
        for patch in sorted((ROOT / 'kits/star2qlte').glob(name + '-*.patch')):
            subprocess.run(['patch', '-p1', '--forward', '-s', '-d', str(copy), '-i', str(patch)], check=True)
    includes[:] = ['-I', str(adreno)] + [part for copy in kit_dirs.values() for part in ('-I', str(copy))]
    c_record = json.loads((ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/bsd/DEVELOPMENT/bsd_init.o.json')
                          .read_text().strip().rstrip(','))
    # The probe keeps its entry under another name: Sdm845FilesetStubs.cpp (with S9_GPU_PROBE) calls it, then publishes the key store.
    compile_unit(ROOT / 'kits/star2qlte/Sdm845GpuProbe.cpp', out / 'Sdm845GpuProbe.o', record,
                 extra=extra + ['-Dnative_s9_gpu_probe=native_s9_gpu_probe_board'])
    adreno_out = out / 'adreno'
    shutil.rmtree(adreno_out, ignore_errors=True)
    candidates = [(p, record) for p in sorted(adreno.glob('NativeAdreno*.cpp'))
                  if p.name not in ('NativeAdrenoClient.cpp', 'NativeAdrenoService.cpp', 'NativeAdrenoAccelerator.cpp')]
    candidates += [(p, c_record) for copy in kit_dirs.values() for p in sorted(copy.glob('*.c'))]
    compiled, failed = {}, []
    for source, rec in candidates:
        obj = adreno_out / (source.stem + ('.kit.o' if source.suffix == '.c' else '.o'))
        if compile_unit(source, obj, rec, check=False, extra=extra):
            compiled[source.name] = obj
        else:
            failed.append(source.name)
    definitions = {}
    for name, obj in compiled.items():
        for symbol in symbols(obj, '-g', '-U'):
            definitions.setdefault(symbol, name)
    wanted, selected = set(symbols(out / 'Sdm845GpuProbe.o', '-u')), []
    while True:
        new = sorted({definitions[s] for s in wanted if s in definitions} - set(selected))
        if not new:
            break
        selected += new
        for name in new:
            wanted |= symbols(compiled[name], '-u')
    missing = sorted(s for s in wanted if ('NativeAdreno' in s or s.startswith(('_native_adreno', '_ArmSmmu4K', '_Adreno')))
                     and s not in definitions and 'NativeAdrenoAccelerator' not in s and 'native_adreno_accelerator_' not in s)
    (out / 'adreno-closure.json').write_text(json.dumps({'selected': selected, 'not_compiled': failed, 'missing': missing}, indent=2) + '\n')
    if missing:
        logs = {name: (adreno_out / (Path(name).stem + '.compile.log')).read_text()[-1500:] for name in failed}
        raise SystemExit('the GPU probe needs driver symbols no unit compiled: ' + ' '.join(missing[:20]) + '\n' + json.dumps(logs, indent=1)[:6000])
    found = [out / 'Sdm845GpuProbe.o'] + [compiled[name] for name in selected]

    # The accelerator, bound to 24B156's IOAcceleratorES
    (out / 'AdrenoMetal').mkdir(exist_ok=True)
    shutil.copy(project / 'UniXNU/drivers/AdrenoMetal/OriginalAcceleratorABI.h', out / 'AdrenoMetal/OriginalAcceleratorABI.h')
    plan = json.loads((ROOT / 'kits/star2qlte/ioaccelerator-base-abi-24B156.json').read_text())
    if (plan['collection_slide'] != '0x0' or plan['operational_overrides'] or plan['instance_bytes'] != 136
            or plan['virtual_entries'] != 168 or plan['metadata_overrides'] != [0, 1, 7]):
        raise SystemExit('the audited 24B156 IOAcceleratorES is not the 136-byte, 168-entry base without overrides')
    accel = adreno_out / 'NativeAdrenoAccelerator.o'
    compile_unit(adreno / 'NativeAdrenoAccelerator.cpp', accel, record, extra=extra + ['-Wno-overloaded-virtual'])
    bindings = {'__ZN15IOAcceleratorESC2EPK11OSMetaClass': int(plan['protected_compatible_constructor_aliases'][0], 16),
                '__ZN15IOAcceleratorESD2Ev': int(plan['nondeleting_destructor'], 16),
                '__ZN15IOAcceleratorES10gMetaClassE': int(plan['metaclass'], 16)}
    undefined = {sym for sym in symbols(accel, '-u') if '15IOAcceleratorES' in sym}
    if undefined - set(bindings):
        raise SystemExit('unexpected IOAcceleratorES imports: ' + ' '.join(sorted(undefined - set(bindings))))
    asm = '.text\n'
    for name in sorted(undefined):
        value = bindings[name]
        if name.endswith('gMetaClassE'):
            asm += f'.globl {name}\n.set {name}, {value:#x}\n'
            continue
        moves = ''.join(f'  {"movz" if i == 0 else "movk"} x16, #{value >> (16 * i) & 0xffff:#x}, lsl #{16 * i}\n' for i in range(4))
        asm += f'.globl {name}\n.p2align 2\n{name}:\n{moves}  br x16\n'
    (adreno_out / 'accelerator-bindings.S').write_text(asm)
    subprocess.run(['xcrun', 'clang', '-target', 'arm64-apple-ios27.0', '-Werror', '-Wno-incompatible-sysroot', '-c',
                    adreno_out / 'accelerator-bindings.S', '-o', adreno_out / 'accelerator-bindings.o'], check=True)
    late = adreno_out / 'NativeAdrenoAccelerator.late.o'
    subprocess.run([llvm / 'llvm-objcopy', '--remove-section=__DATA,__mod_init_func',
                    '--globalize-symbol=__GLOBAL__sub_I_NativeAdrenoAccelerator.cpp', accel, late], check=True)
    found += [late, adreno_out / 'accelerator-bindings.o']

    # The GMU, SQE and zap firmware: Samsung's, never in git (unixnu-s9plus/out/firmware/, git-ignored); empty without them.
    # In __TEXT, not __DATA,__const (which the kernel link folds into __DATA_CONST): in the 24B156 fileset our __DATA_CONST has
    # 0x8000 bytes before the next kept kext (AppleARMPlatform), and the 78 KB of firmware overflowed it. __TEXT is placed in a
    # hole of __PRELINK_TEXT, and the probe only reads the blobs.
    fwdir = next((d / 'unixnu-s9plus/out/firmware' for d in [ROOT, *ROOT.parents] if (d / 'unixnu-s9plus').is_dir()), ROOT / 'missing')
    text, sizes = '.section __TEXT,__const\n', {}
    for symbol, name in (('s9_a630_gmu', 'a630_gmu.bin'), ('s9_a630_sqe', 'a630_sqe.fw'), ('s9_a630_zap', 'a630_zap.mbn'),
                         ('s9_bt_hcd', 'bcm4361B2_murata.hcd')):   # Bluetooth's patch file (Sdm845Bluetooth.cpp, s9bt=5)
        firmware = fwdir / name
        sizes[name] = firmware.stat().st_size if firmware.is_file() else 0
        body = f'  .incbin "{firmware}"\n' if firmware.is_file() else ''
        text += f'.p2align 2\n.globl _{symbol}\n.globl _{symbol}_end\n_{symbol}:\n' + body + f'_{symbol}_end:\n'
    # The SLPI's sensor registry and configs (Sdm845Slpi.cpp, stage 4), copied off the phone into out/firmware/sensors (from
    # /mnt/vendor/persist/sensors) and out/firmware/vendor-sensors (from /vendor/etc/sensors): "S9FS", a count, then per file the path
    # length, the size, the path and the data, each padded to 4 bytes. Empty without them.
    import struct
    packed = []
    for local, served in (('sensors', '/mnt/vendor/persist/sensors'), ('vendor-sensors', '/vendor/etc/sensors')):
        base = fwdir / local
        for f in sorted(base.rglob('*')) if base.is_dir() else []:
            if f.is_file():
                packed.append((served + '/' + f.relative_to(base).as_posix(), f.read_bytes()))
    pad = lambda b: b + bytes(-len(b) % 4)
    blob = b'S9FS' + struct.pack('<I', len(packed)) + b''.join(
        struct.pack('<II', len(p.encode()), len(d)) + pad(p.encode()) + pad(d) for p, d in packed)
    (out / 'slpi-files.bin').write_bytes(blob)
    text += f'.p2align 2\n.globl _s9_slpi_files\n.globl _s9_slpi_files_end\n_s9_slpi_files:\n  .incbin "{out / "slpi-files.bin"}"\n_s9_slpi_files_end:\n'
    sizes['slpi files'] = len(packed)
    (out / 'gmu-firmware.S').write_text(text)
    subprocess.run(['xcrun', 'clang', '-target', 'arm64-apple-ios27.0', '-Werror', '-Wno-incompatible-sysroot', '-c',
                    out / 'gmu-firmware.S', '-o', out / 'gmu-firmware.o'], check=True)
    found.append(out / 'gmu-firmware.o')
    print('Adreno740 closure (24B156): ' + ' '.join(selected) + (('; not compiled: ' + ' '.join(failed)) if failed else '')
          + f'; accelerator bindings {len(undefined)}; firmware {sizes}')
    return found

if FILESET:
    no_ubsan = ['-fno-sanitize=signed-integer-overflow']   # 12377's flags turn it on; the kernel exports no minimal runtime
    no_ubsan.append('-DS9_OWNER_VOLUMES_24B156')   # Sdm845UfsProbe.cpp's owner volumes: 24B156's OS and SystemOS
    for name in ('Sdm845UfsProbe', 'Sdm845TouchProbe', 'Sdm845UsbProbe', 'Sdm845Buttons', 'Sdm845Thermal', 'Sdm845Battery',
                 'Sdm845Wifi', 'Sdm845WifiNet', 'Sdm845Slpi', 'Sdm845Bluetooth', 'Sdm845Audio', 'Sdm845Motor', 'Sdm845Modem', 'Sdm845Camera', 'Sdm845FilesetStubs'):
        extra = no_ubsan + (['-DS9_GPU_PROBE'] if GPU and name == 'Sdm845FilesetStubs' else [])
        if name == 'Sdm845Camera':   # the sensors' register lists, made from the phone's own vendor files (never in git)
            cam = next((d / 'unixnu-s9plus/out/cam' for d in [ROOT, *ROOT.parents] if (d / 'unixnu-s9plus').is_dir()), None)
            if cam and all((cam / f'{n}.h').is_file() for n in ('imx320', 'imx345')):
                extra = [*extra, '-DS9_CAMERA_TABLES', *(f'-DS9_{n.upper()}_TABLES="{cam}/{n}.h"' for n in ('imx320', 'imx345'))]
                if (cam / 's5k3m3.h').is_file():   # the telephoto; without it zoom is the main lens's alone
                    extra.append(f'-DS9_S5K3M3_TABLES="{cam}/s5k3m3.h"')
        compile_unit(ROOT / f'kits/star2qlte/{name}.cpp', out / f'{name}.o', record, extra=extra)
        objects.append(out / f'{name}.o')
    # The owned AppleKeyStore (m4-ios27-root27): UniXNU's AppleKeyStoreState (NativeKeyStoreEvents.cpp, staged by the 24B156
    # components' include) with package/AppleKeyStoreState-24B156.patch (24B156's AKSIdentity selectors), from a copy, as the
    # 21H461 Adreno build does, so the component stays unchanged; and package/KeyStoreProbe.cpp, which publishes it on
    # IOResources (offline-key-events=1 aks=1) when Sdm845FilesetStubs.cpp's GPU stub calls native_keystore_probe. As
    # build-gop-legacy-display.py does on 21H461, the class's static initializer leaves __mod_init_func and is exported, so
    # the probe registers the metaclass only when it publishes.
    aks_src = ROOT / 'drivers/AppleKeyStoreState/NativeKeyStoreEvents.cpp'
    if not aks_src.is_file():
        raise SystemExit('AppleKeyStoreState is not staged: add it to the 24B156 components include')
    aks_copy = out / 'apple-key-store-state'
    shutil.rmtree(aks_copy, ignore_errors=True)
    (aks_copy / 'drivers/AppleKeyStoreState').mkdir(parents=True)
    shutil.copy(aks_src, aks_copy / 'drivers/AppleKeyStoreState/NativeKeyStoreEvents.cpp')
    subprocess.run(['patch', '-p1', '-s', '-d', aks_copy, '-i', ROOT / 'kits/star2qlte/AppleKeyStoreState-24B156.patch'], check=True)
    compile_unit(aks_copy / 'drivers/AppleKeyStoreState/NativeKeyStoreEvents.cpp', out / 'NativeKeyStoreEvents.o', record,
                 extra=no_ubsan)
    llvm = Path(subprocess.check_output(['brew', '--prefix', 'llvm'], text=True).strip()) / 'bin'
    subprocess.run([llvm / 'llvm-objcopy', '--remove-section=__DATA,__mod_init_func',
                    '--globalize-symbol=__GLOBAL__sub_I_NativeKeyStoreEvents.cpp',
                    out / 'NativeKeyStoreEvents.o', out / 'NativeKeyStoreEvents.late.o'], check=True)
    compile_unit(ROOT / 'kits/star2qlte/KeyStoreProbe.cpp', out / 'KeyStoreProbe.o', record, extra=no_ubsan)
    objects += [out / 'NativeKeyStoreEvents.late.o', out / 'KeyStoreProbe.o']
    # Panel brightness (s9backlight=1): package/Sdm845Backlight.cpp, sheng's AppleARMBacklight service over DSI DCS 0x51, with its
    # static initializer out of __mod_init_func and exported, as above; package/Sdm845BacklightProbe.cpp runs it when the boot
    # argument asks (LegacyDisplayProbe.cpp's late probe calls s9_backlight_probe).
    compile_unit(ROOT / 'kits/star2qlte/Sdm845Backlight.cpp', out / 'Sdm845Backlight.o', record, extra=no_ubsan)
    subprocess.run([llvm / 'llvm-objcopy', '--remove-section=__DATA,__mod_init_func',
                    '--globalize-symbol=__GLOBAL__sub_I_Sdm845Backlight.cpp',
                    out / 'Sdm845Backlight.o', out / 'Sdm845Backlight.late.o'], check=True)
    compile_unit(ROOT / 'kits/star2qlte/Sdm845BacklightProbe.cpp', out / 'Sdm845BacklightProbe.o', record, extra=no_ubsan)
    objects += [out / 'Sdm845Backlight.late.o', out / 'Sdm845BacklightProbe.o']
    # The audio service iOS's plug-in opens (s9adsp=5): the same way; Sdm845Slpi.cpp's audioServiceStart runs its static initializer.
    compile_unit(ROOT / 'kits/star2qlte/Sdm845AudioService.cpp', out / 'Sdm845AudioService.o', record, extra=no_ubsan)
    subprocess.run([llvm / 'llvm-objcopy', '--remove-section=__DATA,__mod_init_func',
                    '--globalize-symbol=__GLOBAL__sub_I_Sdm845AudioService.cpp',
                    out / 'Sdm845AudioService.o', out / 'Sdm845AudioService.late.o'], check=True)
    objects.append(out / 'Sdm845AudioService.late.o')
    # USB device mode (HANDOFF "USB to the Mac"): Sdm845Dwc3 on 24B156's own AppleUSBXDCI. The class header comes from the audited
    # fixture (package/usb-xdci-24B156.json, scripts/audit-usb-xdci-fileset.py): 280 slots, 0x2650 bytes, the pure SoC hooks, the
    # IOService slots AppleUSBXDCI and IOUSBDeviceController override, and sheng's QcomDwc3 slot macros. Sdm845Dwc3.cpp is compiled
    # from a copy beside that header (its own directory holds 21H461's) and sees XDCI_ABI_24B156. Every compiled vtable slot is
    # checked, and the original functions are reached through trampolines (a fileset moves our text and keeps the kexts at their
    # kernelcache addresses); the metaclass and the vtable stay absolute. Its static initializer leaves __mod_init_func:
    # native_s9_usb_start's worker runs it once AppleUSBXDCI has loaded.
    sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
    import native_prelink as np  # noqa: E402
    usb_abi = json.loads((ROOT / 'kits/star2qlte/usb-xdci-24B156.json').read_text())
    if usb_abi['collection_slide'] != '0x0' or len(usb_abi['slots']) != 280 or usb_abi['instance_size'] != '0x2650':
        raise SystemExit('Sdm845Dwc3: not the 24B156 AppleUSBXDCI fixture')
    usb_slots = [int(t, 16) for t, _ in usb_abi['slots']]
    usb_pure = set(usb_abi['pure_slots'])
    usb_family = [range(int(a, 16), int(b, 16)) for a, b in usb_abi['family_text']]
    usb_macros = {int(k): v for k, v in usb_abi['macros'].items()}
    USB_OVERRIDES = {14: 'void free()', 21: 'bool init(OSDictionary *properties=nullptr)', 44: 'IOReturn setProperties(OSObject *)',
                     86: 'bool start(IOService *)', 87: 'void stop(IOService *)', 94: 'bool terminate(IOOptionBits options=0)',
                     111: 'IOWorkLoop *getWorkLoop() const',
                     117: 'IOReturn callPlatformFunction(const OSSymbol *,bool,void *,void *,void *,void *)',
                     155: 'IOReturn setPowerState(unsigned long,IOService *)',
                     156: 'unsigned long maxCapabilityForDomainState(IOPMPowerFlags)',
                     157: 'unsigned long initialPowerStateForDomainState(IOPMPowerFlags)',
                     159: 'IOReturn powerStateWillChangeTo(IOPMPowerFlags,unsigned long,IOService *)',
                     160: 'IOReturn powerStateDidChangeTo(IOPMPowerFlags,unsigned long,IOService *)'}
    if sorted([0, 1, 7, *USB_OVERRIDES]) != usb_abi['service_overrides']:
        raise SystemExit('Sdm845Dwc3: the IOService overrides are not the fixture\'s')
    usb_out = out / 'usb-fileset'
    shutil.rmtree(usb_out, ignore_errors=True)
    usb_out.mkdir(parents=True)
    usb_header = ('// Generated by build-sdm845-ufs-probe.py --fileset from package/usb-xdci-24B156.json; opaque private storage only.\n'
                  '#pragma once\n#include <IOKit/IOService.h>\n#define XDCI_ABI_24B156 1\n')
    usb_header += ''.join(f'#define {m["name"]} opaque{k}\n' for k, m in sorted(usb_macros.items()))
    usb_header += (f'class AppleUSBXDCI : public IOService {{\n OSDeclareAbstractStructors(AppleUSBXDCI)\n'
                   f' unsigned char originalPrivate[{usb_abi["instance_size"]}-sizeof(IOService)];\npublic:\n')
    usb_header += ''.join(f' {USB_OVERRIDES[i]} override;\n' for i in sorted(USB_OVERRIDES))
    for i in range(168, len(usb_slots)):
        m = usb_macros.get(i, {'returns': 'void', 'parameters': ''})
        usb_header += f' virtual {m["returns"]} opaque{i}({m["parameters"]}){"=0" if i in usb_pure else ""};\n'
    usb_header += f'}};\nstatic_assert(sizeof(AppleUSBXDCI)=={usb_abi["instance_size"]},"AppleUSBXDCI\'s instance size in 24B156");\n'
    (usb_out / 'OriginalUsbXdciABI.h').write_text(usb_header)
    shutil.copy(ROOT / 'kits/star2qlte/Sdm845Dwc3.cpp', usb_out / 'Sdm845Dwc3.cpp')
    usb_obj = usb_out / 'Sdm845Dwc3.o'
    compile_unit(usb_out / 'Sdm845Dwc3.cpp', usb_obj, record,
                 extra=no_ubsan + ['-Wno-overloaded-virtual', '-I', str(ROOT / 'kits/star2qlte')])
    usb_raw = usb_obj.read_bytes()
    usb_image = np.macho(usb_raw)
    st = next(p for c, p, _ in usb_image['commands'] if c == 2)
    sy, nsyms, strings, _ = struct.unpack_from('<4I', usb_raw, st + 8)
    usb_symbols = []
    for i in range(nsyms):
        ix, kind, _, _, va = struct.unpack_from('<IBBHQ', usb_raw, sy + i * 16)
        usb_symbols.append((usb_raw[strings + ix:usb_raw.index(b'\0', strings + ix)].decode(), va, kind))
    usb_vtable = next(va for name, va, _ in usb_symbols if name == '__ZTV14Sdm845Dwc3Xdci')
    usb_entries = {}
    for seg in usb_image['segments']:
        for sec in seg['sections']:
            if sec['va'] <= usb_vtable < sec['va'] + sec['size']:
                ro, rc = struct.unpack_from('<2I', usb_raw, sec['command_offset'] + 56)
                for i in range(rc):
                    offset, bits = struct.unpack_from('<2I', usb_raw, ro + i * 8)
                    if bits >> 27 & 1 and bits >> 28 == 0 and bits >> 25 & 3 == 3:
                        usb_entries[sec['va'] + offset] = usb_symbols[bits & 0xffffff][0]
    usb_compiled = [usb_entries.get(usb_vtable + 16 + i * 8) for i in range(len(usb_slots))]
    if not all(usb_compiled) or usb_vtable + 16 + len(usb_slots) * 8 in usb_entries:
        raise SystemExit(f'Sdm845Dwc3: the vtable does not have exactly {len(usb_slots)} slots')
    usb_bindings = {name: int(va, 16) for name, va in usb_abi['bindings'].items()}
    usb_owned, usb_original, usb_native = [], [], []
    for i, name in enumerate(usb_compiled):
        if name.startswith(('__ZN14Sdm845Dwc3Xdci', '__ZNK14Sdm845Dwc3Xdci')):
            usb_owned.append(i)
        elif '12AppleUSBXDCI' in name:
            if i in usb_pure or not any(usb_slots[i] in r for r in usb_family):
                raise SystemExit(f'Sdm845Dwc3: slot {i} ({name}) is not original AppleUSBXDCI or IOUSBDeviceController code')
            if usb_bindings.setdefault(name, usb_slots[i]) != usb_slots[i]:
                raise SystemExit(f'Sdm845Dwc3: {name} has two original addresses')
            usb_original.append(i)
        else:
            if i >= 168 or i in usb_abi['service_overrides'] or any(usb_slots[i] in r for r in usb_family):
                raise SystemExit(f'Sdm845Dwc3: slot {i} ({name}) is not inherited from IOService')
            usb_native.append(i)
    if not usb_pure <= set(usb_owned):
        raise SystemExit(f'Sdm845Dwc3: abstract slots {sorted(usb_pure - set(usb_owned))} not implemented')
    usb_undefined = {n for n, _, k in usb_symbols if k == 1 and '12AppleUSBXDCI' in n}
    if not usb_undefined <= set(usb_bindings):
        raise SystemExit('Sdm845Dwc3: unbound AppleUSBXDCI imports: ' + ', '.join(sorted(usb_undefined - set(usb_bindings))))
    USB_DATA = {'__ZN12AppleUSBXDCI10gMetaClassE', '__ZTV12AppleUSBXDCI'}
    usb_asm = '.text\n'
    for name in sorted(usb_undefined):
        value = usb_bindings[name]
        if name in USB_DATA:
            continue
        moves = ''.join(f'  {"movz" if i == 0 else "movk"} x16, #{value >> (16 * i) & 0xffff:#x}, lsl #{16 * i}\n' for i in range(4))
        usb_asm += f'.globl {name}\n.p2align 2\n{name}:\n{moves}  br x16\n'
    usb_asm += ''.join(f'.globl {n}\n.set {n}, {usb_bindings[n]:#x}\n' for n in sorted(usb_undefined & USB_DATA))
    (usb_out / 'usb-bindings.S').write_text(usb_asm)
    subprocess.run(['xcrun', 'clang', '-target', 'arm64-apple-ios27.0', '-Werror', '-Wno-incompatible-sysroot', '-c',
                    usb_out / 'usb-bindings.S', '-o', usb_out / 'usb-bindings.o'], check=True)
    usb_late = usb_out / 'Sdm845Dwc3.late.o'
    subprocess.run([llvm / 'llvm-objcopy', '--remove-section=__DATA,__mod_init_func', '--globalize-symbol=__GLOBAL__sub_I_Sdm845Dwc3.cpp',
                    usb_obj, usb_late], check=True)
    objects += [usb_late, usb_out / 'usb-bindings.o']
    (usb_out / 'report.json').write_text(json.dumps(dict(owned=usb_owned, original=usb_original, inherited=usb_native,
                                                         bindings={n: hex(usb_bindings[n]) for n in sorted(usb_undefined)}), indent=1) + '\n')
    print(f'Sdm845Dwc3 (24B156): {len(usb_owned)} owned, {len(usb_original)} original and {len(usb_native)} IOService slots, '
          f'{len(usb_undefined)} AppleUSBXDCI bindings')
    if GPU:
        objects += gpu_closure(no_ubsan, llvm)
    for stale in ('adreno-objects.txt', 'usb-objects.txt'):   # build-sdm845-ufs-block-bindings.py adds these when present
        (out / stale).unlink(missing_ok=True)
    (out / 'fileset-objects.txt').write_text(''.join(f'{o}\n' for o in objects))
    archive = out / 'libSdm845UfsProbe.a'
    archive.unlink(missing_ok=True)
    subprocess.run(['xcrun', 'ar', 'rcs', archive, *objects], check=True)
    print(f'Sdm845UfsProbe (fileset): {len(objects)} units, {archive}')
    raise SystemExit(0)
