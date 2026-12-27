#!/usr/bin/env python3
"""Bind UniXNU's GOP display (GopFramebuffer's NativeLegacyDisplay) to iOS 27.2.1's own IOMobileFramebufferLegacy, in a fileset kernel.

    build-gop-legacy-display-fileset.py --audit legacy-display-24B156.json

Runs after build-sdm845-ufs-probe.py --fileset in board.toml's 24B156 archives and writes build/native-legacy-display/
libNativeLegacyDisplay.late.a, which UniXNU's kernel link force-loads with CONFIG_XNU_NATIVE_LEGACY_DISPLAY (star2qlte-ios27_defconfig);
its offline-legacy-start.patch and offline-component-load-probes.patch (in this kernel's series) start it.

What it is: UniXNU-sheng's scripts/build-gop-legacy-display-27.py (the iPadOS 27 builder) for the class header, with this board's
fileset binding (build-software-aes-fileset.py, build-sdm845-ufs-block-bindings.py) and only the display, as
build-gop-legacy-display.py is on 21H461:
- The class header comes from the audited fixture (package/legacy-display-24B156.json, scripts/audit-legacy-display-fileset.py):
  379 slots, the pure ones, the instance size (0x1de0), the display and swap request fields, the slots the backend overrides.
  This kernel is plain arm64 and the kexts' pointer authentication is rewritten away, so the opaque slots keep plain names (the
  iPadOS builder renames them for their arm64e diversities) and the vtable is checked by name and count, as SoftwareAES's is.
- Every original function is reached through a trampoline in our text (movz/movk x16, br x16): a fileset moves our __TEXT_EXEC
  and keeps the kexts at their kernelcache addresses. The metaclass and the vtable, which only data names, stay absolute.
- The board probe (package/LegacyDisplayProbe.cpp, as on 21H461), NativeGOPPresenter, and a support unit: the iPadOS 27 default
  surface factory (sheng's) and the copy bound by the surface's memory descriptor.
- The HID input device (UniXNU's ShengHidInput, NativeHidInput.cpp unchanged, with package/HidInputProbe.cpp), bound the same way
  to 24B156's IOHIDDevice from package/hid-device-24B156.json (scripts/audit-hid-device-fileset.py). The owned AppleKeyStore is already in the UFS probe archive (the late probe's native_keystore_probe call finds it
  published and returns).
"""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

from kernel_target import ARCH, IOS_VERSION, TRIPLE

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
import native_prelink as np  # noqa: E402

if ARCH != 'arm64' or IOS_VERSION.split('.')[0] != '27':
    raise SystemExit('build-gop-legacy-display-fileset.py is for the plain arm64 iOS 27 fileset kernel')
audit_name = sys.argv[sys.argv.index('--audit') + 1] if '--audit' in sys.argv else 'legacy-display-24B156.json'
ABI_PATH = ROOT / 'kits/star2qlte' / Path(audit_name).name
abi = json.loads(ABI_PATH.read_text())
if abi['collection_slide'] != '0x0' or len(abi['slots']) != 379:
    raise SystemExit('legacy display: not a 24B156 fileset fixture')
OUT = ROOT / 'build/native-legacy-display'
OUT.mkdir(parents=True, exist_ok=True)
BASE = abi.get('base_slots', 168)
slots = [int(t, 16) for t, _ in abi['slots']]
PURE_TARGET = int(abi['pure_target'], 16)
pure = {i for i, t in enumerate(slots) if t == PURE_TARGET}
family = range(*(int(x, 16) for x in abi['family_text']))
D, R = abi['display'], abi['request']
llvm = Path(subprocess.check_output(['brew', '--prefix', 'llvm'], text=True).strip()) / 'bin'


def run(cmd, **kw):
    return subprocess.check_output([str(x) for x in cmd], timeout=300, **kw)


def require(v, why):
    if not v:
        raise SystemExit('legacy display: ' + why)


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


# The header (sheng's build-gop-legacy-display-27.py, without the arm64e renames)
PROTOTYPES = {
    'isMainDisplay': 'bool isMainDisplay()', 'getDotPitch': 'IOReturn getDotPitch(uint32_t *)',
    'supportedFrameInfo': 'IOReturn supportedFrameInfo(uint32_t,uint32_t *,char *,uint32_t *)=0',
    'getDisplayDimensions': 'void getDisplayDimensions(uint32_t *,uint32_t *)', 'startHardware': 'bool startHardware()',
    'kickSwapQueue': 'void kickSwapQueue()', 'completeCurrentSwap': 'void completeCurrentSwap()',
    'validateSwap': 'bool validateSwap(const OriginalLegacySwapRequest *)',
    'getRefreshAttributes': 'bool getRefreshAttributes(uint64_t *,bool)',
    'collectCompletionReports': 'IOReturn collectCompletionReports(uint32_t,void *,uint32_t *,uint32_t)=0',
    'applyStateRequest': 'int applyStateRequest(OriginalLegacyStateRequest *,bool)',
    # Slot 366: swap_wait_gated calls it (this only, result logged) after a swap waited 5 s, then cancels its own queue (slot 367).
    'cancelSwapsAfterTimeout': 'bool cancelSwapsAfterTimeout()',
    # Slot 316 initializes optional family state and returns void; x0 is not an IOSurface result.
    'create_default_fb_surface': 'void create_default_fb_surface()'}
by_slot = {slot: name for name, slot in abi['methods'].items()}
leaves = ' '.join(f'LEAF({i})' for i in abi['leaves'])
header = f'''// SPDX-License-Identifier: BSD-2-Clause-Patent
// Opaque ABI storage for the original iOS 27.2.1 (24B156) class, generated by build-gop-legacy-display-fileset.py from
// {ABI_PATH.name}. Only qualified base prototypes may be called from source; opaque entries are original dispatch targets only.
#pragma once
#include <IOKit/IOService.h>
#include <libkern/libkern.h>
extern "C" OSObject *native_legacy_default_surface_create(OSObject *,uint32_t,uint32_t);
struct OriginalLegacySwapRequest;
struct OriginalLegacyStateRequest {{uint32_t skipRequested,requested,skipPowered,powered;uint8_t changed;uint8_t pad[11];}};
static constexpr unsigned kLegacyVsyncClients={D['vsync_clients']};
static constexpr unsigned kRequestRect0={R['rect0']},kRequestRect1={R['rect1']},kRequestMasks={R['masks']},kRequestOptions={R['options']},kRequestDims={R['dims']},kRequestSurfaces={R['surfaces']};
#define NATIVE_LEGACY_LEAVES(LEAF) {leaves}
#define NATIVE_LEGACY_DEFAULT_SURFACE 1
#define NATIVE_LEGACY_CANCEL_SWAPS 1
static constexpr unsigned kLegacyDefaultSurface={D['default_surface']};
class IOMobileFramebufferLegacy : public IOService {{
 OSDeclareAbstractStructors(IOMobileFramebufferLegacy)
 unsigned char originalPrivate[{abi['instance_size']}-sizeof(IOService)];
public:
 bool installDefaultSurface(uint32_t width,uint32_t height) {{
  auto self=reinterpret_cast<unsigned char *>(this);
  OSObject *root=nullptr,*surface=nullptr;
  memcpy(&surface,self+kLegacyDefaultSurface,sizeof(surface));
  if(surface)return true;
  memcpy(&root,self+{D['surface_root']},sizeof(root));
  if(!root)return false;
  surface=native_legacy_default_surface_create(root,width,height);
  if(!surface)return false;
  // Transfer the factory reference to the family; its stop path releases this field.
  memcpy(self+kLegacyDefaultSurface,&surface,sizeof(surface));
  return true;
 }}
 void installBootDimensions(uint32_t width,uint32_t height) {{
  memcpy(reinterpret_cast<unsigned char *>(this)+{D['width']},&width,4);memcpy(reinterpret_cast<unsigned char *>(this)+{D['height']},&height,4);
 }}
 const OriginalLegacySwapRequest *pendingSwapRequest() const {{
  const OriginalLegacySwapRequest *request=nullptr;
  memcpy(&request,reinterpret_cast<const unsigned char *>(this)+{D['head']},sizeof(request));return request;
 }}
 // Tail queue: head {D['head']}, tail pointer {D['tail']}, each request's next {R['next']} and previous-link {R['prev']}; the head moves
 // to the current-swap slot {D['current']} for the original completion body.
 bool activateOnlyPendingSwap(const OriginalLegacySwapRequest *request) {{
  auto self=reinterpret_cast<unsigned char *>(this);
  auto bytes=reinterpret_cast<const unsigned char *>(request);
  const void *current=nullptr,*head=nullptr,*tail=nullptr,*next=nullptr,*previous=nullptr;
  memcpy(&current,self+{D['current']},8);memcpy(&head,self+{D['head']},8);memcpy(&tail,self+{D['tail']},8);
  if(!request || current || head!=request)return false;
  memcpy(&next,bytes+{R['next']},8);memcpy(&previous,bytes+{R['prev']},8);
  if(previous!=self+{D['head']})return false;
  if(next) {{
   const void *link=self+{D['head']};
   memcpy(const_cast<unsigned char *>(reinterpret_cast<const unsigned char *>(next))+{R['prev']},&link,8);
  }} else if(tail!=bytes+{R['next']})return false;
  memcpy(self+{D['current']},&request,8);
  if(next) {{memcpy(self+{D['head']},&next,8);}}
  else {{const void *empty=nullptr,*emptyTail=self+{D['head']};memcpy(self+{D['head']},&empty,8);memcpy(self+{D['tail']},&emptyTail,8);}}
  return true;
 }}
 void free() override;
 bool init(OSDictionary *properties=nullptr) override;
 IOReturn setProperties(OSObject *) override;
 void systemWillShutdown(IOOptionBits) override;
 IOService *probe(IOService *,SInt32 *) override;
 bool start(IOService *) override;
 void stop(IOService *) override;
 IOWorkLoop *getWorkLoop() const override;
 IOReturn newUserClient(task_t,void *,UInt32,IOUserClient **) override;
 IOReturn setPowerState(unsigned long,IOService *) override;
'''
for i in range(BASE, len(slots)):
    if i in by_slot:
        header += f' virtual {PROTOTYPES[by_slot[i]]};\n'
    elif i in pure:
        header += f' virtual __attribute__((noreturn)) void opaque{i}()=0;\n'
    else:
        header += f' virtual __attribute__((deprecated("Unclassified ABI: never call from source"))) void opaque{i}();\n'
header += f'}};\nstatic_assert(sizeof(IOMobileFramebufferLegacy)=={abi["instance_size"]},"Actual original instance extent");\n'
(OUT / 'OriginalLegacyFramebufferABI.h').write_text(header)

# The kernel's own C++ flags (build-arm-driver.py's), without signed-overflow checks: 12377's flags turn them on and the
# kernel exports no minimal runtime (build-sdm845-ufs-probe.py does the same)
record = json.loads((ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/IOPlatformExpert.cpo.json')
                    .read_text().strip().rstrip(','))


def compile_cpp(src, dst, extra=()):
    cmd, args, i = [], record['arguments'], 0
    while i < len(args):
        value = args[i]
        if value == record['file']:
            cmd.append(str(src))
        elif value == '-o':
            cmd += ['-o', str(dst)]
            i += 1
        elif value == '-Xclang' and args[i + 1].startswith('-W'):
            i += 1
        elif not value.startswith('-W'):
            cmd.append(value)
        i += 1
    cmd += ['-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unnecessary-virtual-specifier', '-Wno-c99-designator',
            '-Wno-reorder-init-list', '-Wno-deprecated-enum-enum-conversion', '-fno-sanitize=signed-integer-overflow',
            '-I', str(ROOT / '.cache/xnu-work/osfmk'), '-I', str(OUT), *extra]
    result = subprocess.run(cmd, cwd=record['directory'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    (dst.parent / f'{dst.stem}.compile.log').write_text(result.stdout)
    require(result.returncode == 0, f'{src.name} does not compile:\n{result.stdout[-3500:]}')


def symbols_of(data):
    image = np.macho(data)
    st = next(p for c, p, _ in image['commands'] if c == 2)
    sy, count, strings, _ = struct.unpack_from('<4I', data, st + 8)
    found = []
    for i in range(count):
        ix, kind, _, _, va = struct.unpack_from('<IBBHQ', data, sy + i * 16)
        found.append((data[strings + ix:data.index(b'\0', strings + ix)].decode(), va, kind))
    return image, found


def late(obj, initializer):
    """The object with its static initializer out of __mod_init_func and exported (the probe runs it), text unchanged."""
    out = obj.with_name(obj.stem + '.late.o')
    run([llvm / 'llvm-objcopy', '--remove-section=__DATA,__mod_init_func', f'--globalize-symbol=__GLOBAL__sub_I_{initializer}', obj, out])

    def code(data):
        info = np.macho(data)
        sec = next(s for g in info['segments'] for s in g['sections'] if s['name'] == '__text')
        return data[sec['fileoff']:sec['fileoff'] + sec['size']]
    require(code(obj.read_bytes()) == code(out.read_bytes()), f'{obj.name}: only initializer registration changes')
    return out


source = ROOT / 'drivers/GopFramebuffer/NativeLegacyDisplay.cpp'
obj = OUT / 'NativeLegacyDisplay.o'
compile_cpp(source, obj)
raw = obj.read_bytes()
image, symbols = symbols_of(raw)
vtable = next(va for name, va, _ in symbols if name == '__ZTV19NativeLegacyDisplay')
entries = {}
for segment in image['segments']:
    for sec in segment['sections']:
        if sec['va'] <= vtable < sec['va'] + sec['size']:
            ro, rc = struct.unpack_from('<2I', raw, sec['command_offset'] + 56)
            for i in range(rc):
                offset, bits = struct.unpack_from('<2I', raw, ro + i * 8)
                if bits >> 27 & 1 and bits >> 28 == 0 and bits >> 25 & 3 == 3:   # extern, 8 bytes, ARM64_RELOC_UNSIGNED
                    entries[sec['va'] + offset] = symbols[bits & 0xffffff][0]
compiled = [entries.get(vtable + 16 + i * 8) for i in range(len(slots))]
require(all(compiled) and vtable + 16 + len(slots) * 8 not in entries, f'NativeLegacyDisplay has exactly {len(slots)} slots')
bindings = {name: int(va, 16) for name, va in abi['bindings'].items()}
owned, original, native = [], [], []
for i, name in enumerate(compiled):
    if name.startswith(('__ZN19NativeLegacyDisplay', '__ZNK19NativeLegacyDisplay')):
        owned.append(i)
    elif '25IOMobileFramebufferLegacy' in name:
        require(i not in pure, f'slot {i} ({name}) is an original abstract slot')
        require(slots[i] in family, f'slot {i} ({name}) is the family\'s code')
        require(bindings.get(name, slots[i]) == slots[i], f'{name}: one original address')
        bindings[name] = slots[i]
        original.append(i)
    else:
        # IOService's own: our kernel's, which the fileset's matcher pairs with the original
        require(i < BASE and slots[i] not in family, f'slot {i} ({name}) is inherited from IOService')
        native.append(i)
require(pure <= set(owned), 'the backend implements every original abstract slot')
# The original class's imports, and the original functions the fixture names (the IOSurface getters and factory, the vsync
# sender and the refresh publisher); the probe and the support unit define the backend's other native_legacy_* imports.
undefined = {n for n, _, k in symbols if k == 1 and ('IOMobileFramebufferLegacy' in n or n in abi['bindings'])}
require(undefined <= set(bindings), 'unbound original imports: ' + ', '.join(sorted(undefined - set(bindings))))
display_late = late(obj, 'NativeLegacyDisplay.cpp')

# The bindings: trampolines for code, absolute values for data
DATA = {'__ZN25IOMobileFramebufferLegacy10gMetaClassE', '__ZTV25IOMobileFramebufferLegacy'}


def trampoline(name, value):
    moves = ''.join(f'  {"movz" if i == 0 else "movk"} x16, #{value >> (16 * i) & 0xffff:#x}, lsl #{16 * i}\n' for i in range(4))
    return f'.globl {name}\n.p2align 2\n{name}:\n{moves}  br x16\n'


# Every function the fixture names (the support unit calls the IOSurface factory too) and the class slots the backend inherits
used = sorted(n for n in bindings if n in undefined or n in abi['bindings'])
(OUT / 'original-bindings.S').write_text('.text\n' + ''.join(trampoline(n, bindings[n]) for n in used if n not in DATA) +
                                         ''.join(f'.globl {n}\n.set {n}, {bindings[n]:#x}\n' for n in used if n in DATA))
run(['xcrun', 'clang', '-target', TRIPLE, '-Werror', '-Wno-incompatible-sysroot', '-c', OUT / 'original-bindings.S',
     '-o', OUT / 'original-bindings.o'])

# The board probe, the presenter and the support unit
probe_source = ROOT / 'kits/star2qlte/LegacyDisplayProbe.cpp'
compile_cpp(probe_source, OUT / 'LegacyDisplayProbe.o')
gop_source = ROOT / 'drivers/GopFramebuffer/NativeGOPPresenter.cpp'
compile_cpp(gop_source, OUT / 'NativeGOPPresenter.o')
gop_late = late(OUT / 'NativeGOPPresenter.o', 'NativeGOPPresenter.cpp')
support = OUT / 'LegacyDisplaySupport24B156.cpp'
support.write_text('''// SPDX-License-Identifier: BSD-2-Clause-Patent
// Generated by build-gop-legacy-display-fileset.py. As UniXNU-sheng's LegacyDisplaySupport27.cpp: the default surface the iOS 27
// family wants before the first swap, and the copy bound by the surface's memory descriptor.
#include <IOKit/IOMemoryDescriptor.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
extern "C" IOMemoryDescriptor *native_legacy_surface_descriptor(OSObject *);
extern "C" OSObject *native_legacy_surface_create(OSObject *,void *,OSDictionary *);
extern "C" IOReturn native_legacy_surface_allocate(OSObject *);
extern "C" uint64_t native_legacy_surface_width(OSObject *),native_legacy_surface_height(OSObject *);
extern "C" uint64_t native_legacy_surface_stride(OSObject *);
extern "C" uint32_t native_legacy_surface_format(OSObject *),native_legacy_surface_planes(OSObject *);
extern "C" OSObject *native_legacy_default_surface_create(OSObject *root,uint32_t width,uint32_t height) {
    if(!root || !width || !height || width>16384 || height>16384)return nullptr;
    const uint64_t stride=(uint64_t(width)*4+127)&~uint64_t(127);
    const uint64_t bytes=(stride*height+4095)&~uint64_t(4095);
    OSDictionary *properties=OSDictionary::withCapacity(6);
    if(!properties)return nullptr;
    const char *keys[]={"IOSurfaceWidth","IOSurfaceHeight","IOSurfaceBytesPerRow",
                        "IOSurfaceBytesPerElement","IOSurfacePixelFormat","IOSurfaceAllocSize"};
    const uint64_t values[]={width,height,stride,4,0x42475241,bytes};
    bool valid=true;
    for(unsigned i=0;i<6 && valid;++i) {
        OSNumber *number=OSNumber::withNumber(values[i],64);
        valid=number && properties->setObject(keys[i],number);
        if(number)number->release();
    }
    OSObject *surface=valid?native_legacy_surface_create(root,nullptr,properties):nullptr;
    properties->release();
    if(!surface){printf("s9fb: default surface factory failed\\n");return nullptr;}
    IOReturn status=native_legacy_surface_allocate(surface);
    IOMemoryDescriptor *memory=native_legacy_surface_descriptor(surface);
    valid=status==kIOReturnSuccess && memory && memory->getLength()>=bytes &&
          native_legacy_surface_width(surface)==width && native_legacy_surface_height(surface)==height &&
          native_legacy_surface_stride(surface)==stride && native_legacy_surface_format(surface)==0x42475241 &&
          native_legacy_surface_planes(surface)==0;
    printf("s9fb: default surface %p status 0x%x valid %u %ux%u stride %llu bytes %llu\\n",
           surface,status,valid,width,height,stride,bytes);
    if(!valid){surface->release();return nullptr;}
    return surface;
}
extern "C" uint64_t native_legacy_surface_allocation(OSObject *surface) {
    IOMemoryDescriptor *memory=native_legacy_surface_descriptor(surface);return memory?memory->getLength():0;
}
''')
compile_cpp(support, OUT / 'LegacyDisplaySupport24B156.o')
members = [display_late, OUT / 'original-bindings.o', OUT / 'LegacyDisplayProbe.o', OUT / 'LegacyDisplaySupport24B156.o', gop_late]

# The HID input device: UniXNU's ShengHidInput (NativeHidInput.cpp, unchanged) on 24B156's own IOHIDDevice, as
# build-sheng-hid-input.py binds it on 21H461, and the board side (package/HidInputProbe.cpp). The class header comes from the
# audited fixture (package/hid-device-24B156.json, scripts/audit-hid-device-fileset.py): 207 slots, 0xd0 bytes, the IOService
# slots IOHIDDevice overrides (21H461's and didTerminate), the four slots NativeHidInput names. Original functions are reached
# through trampolines like the display's; the metaclass and the vtable stay absolute.
HID_ABI_PATH = ROOT / 'kits/star2qlte/hid-device-24B156.json'
hid_abi = json.loads(HID_ABI_PATH.read_text())
require(hid_abi['collection_slide'] == '0x0' and len(hid_abi['slots']) == 207 and hid_abi['instance_size'] == '0xd0',
        'HID: not the 24B156 IOHIDDevice fixture')
hid_slots = [int(t, 16) for t, _ in hid_abi['slots']]
hid_family = range(*(int(x, 16) for x in hid_abi['family_text']))
hid_pure = {i for i, t in enumerate(hid_slots) if t == int(hid_abi['pure_target'], 16)}
require(hid_pure == {180}, 'HID: slot 180 is the one pure slot')
HID_OVERRIDES = {   # IOService slot: its IOHIDDevice override's declaration
    12: 'IOReturn Dispatch(IORPC)', 14: 'void free()', 21: 'bool init(OSDictionary *properties=nullptr)',
    23: 'bool setProperty(const OSSymbol *,OSObject *)', 76: 'bool willTerminate(IOService *,IOOptionBits)',
    77: 'bool didTerminate(IOService *,IOOptionBits,bool *)',
    81: 'IOReturn configureReport(IOReportChannelList *,IOReportConfigureAction,void *,void *)',
    82: 'IOReturn updateReport(IOReportChannelList *,IOReportUpdateAction,void *,void *)',
    86: 'bool start(IOService *)', 87: 'void stop(IOService *)', 91: 'bool handleOpen(IOService *,IOOptionBits,void *)',
    92: 'void handleClose(IOService *,IOOptionBits)', 93: 'bool handleIsOpen(const IOService *) const',
    101: 'bool matchPropertyTable(OSDictionary *,SInt32 *)', 132: 'IOReturn message(UInt32,IOService *,void *)',
    140: 'IOReturn newUserClient(task_t,void *,UInt32,OSDictionary *,IOUserClient **)'}
require(sorted([0, 1, 7, *HID_OVERRIDES]) == hid_abi['service_overrides'], 'HID: the IOService overrides are the fixture\'s')
HID_NAMED = {171: 'virtual OSString *newTransportString() const', 173: 'virtual OSString *newProductString() const',
             180: 'virtual IOReturn newReportDescriptor(IOMemoryDescriptor **) const=0',
             181: 'virtual IOReturn handleReport(IOMemoryDescriptor *,unsigned,IOOptionBits)'}
require(set(HID_NAMED) == {int(k) for k in hid_abi['named_slots']}, 'HID: the named slots are the fixture\'s')
hid_header = f"""// Opaque ABI storage for the original iOS 27.2.1 (24B156) IOHIDDevice, generated by build-gop-legacy-display-fileset.py from
// {HID_ABI_PATH.name}. Only the named prototypes may be called from source; opaque entries are original dispatch targets only.
#pragma once
#include <IOKit/IOService.h>
#include <IOKit/IOMemoryDescriptor.h>
class IOHIDDevice : public IOService {{
 OSDeclareAbstractStructors(IOHIDDevice)
 unsigned char originalPrivate[{hid_abi['instance_size']}-sizeof(IOService)];
public:
 using IOService::setProperty;
"""
hid_header += ''.join(f' {HID_OVERRIDES[i]} override;\n' for i in sorted(HID_OVERRIDES))
for i in range(BASE, len(hid_slots)):
    hid_header += f' {HID_NAMED[i]};\n' if i in HID_NAMED else \
        f' virtual __attribute__((deprecated("Unqualified prototype: never call from source"))) void opaque{i}();\n'
hid_header += f'}};\nstatic_assert(sizeof(IOHIDDevice)=={hid_abi["instance_size"]},"Original device instance size");\n'
(OUT / 'OriginalHidDeviceABI.h').write_text(hid_header)
unixnu_drivers = ROOT.parents[4] / 'drivers'
hid_source = next(p for p in (ROOT / 'drivers/ShengHidInput/NativeHidInput.cpp', unixnu_drivers / 'ShengHidInput/NativeHidInput.cpp')
                  if p.exists())
hid_obj = OUT / 'NativeHidInput.o'
compile_cpp(hid_source, hid_obj)
hid_raw = hid_obj.read_bytes()
hid_image, hid_symbols = symbols_of(hid_raw)
hid_vtable = next(va for name, va, _ in hid_symbols if name == '__ZTV14NativeHidInput')
hid_entries = {}
for segment in hid_image['segments']:
    for sec in segment['sections']:
        if sec['va'] <= hid_vtable < sec['va'] + sec['size']:
            ro, rc = struct.unpack_from('<2I', hid_raw, sec['command_offset'] + 56)
            for i in range(rc):
                offset, bits = struct.unpack_from('<2I', hid_raw, ro + i * 8)
                if bits >> 27 & 1 and bits >> 28 == 0 and bits >> 25 & 3 == 3:
                    hid_entries[sec['va'] + offset] = hid_symbols[bits & 0xffffff][0]
hid_compiled = [hid_entries.get(hid_vtable + 16 + i * 8) for i in range(len(hid_slots))]
require(all(hid_compiled) and hid_vtable + 16 + len(hid_slots) * 8 not in hid_entries,
        f'NativeHidInput has exactly {len(hid_slots)} slots')
hid_bindings = {name: int(va, 16) for name, va in hid_abi['bindings'].items()}
hid_owned, hid_original, hid_native = [], [], []
for i, name in enumerate(hid_compiled):
    if name.startswith(('__ZN14NativeHidInput', '__ZNK14NativeHidInput')):
        hid_owned.append(i)
    elif '11IOHIDDevice' in name:
        require(i not in hid_pure and hid_slots[i] in hid_family, f'HID slot {i} ({name}) is the family\'s code')
        require(hid_bindings.get(name, hid_slots[i]) == hid_slots[i], f'{name}: one original address')
        hid_bindings[name] = hid_slots[i]
        hid_original.append(i)
    else:
        require(i < BASE and i not in hid_abi['service_overrides'] and hid_slots[i] not in hid_family,
                f'HID slot {i} ({name}) is inherited from IOService')
        hid_native.append(i)
require(hid_owned == [0, 1, 7, 14, 86, 87, 111, 171, 173, 180], f'HID: only the qualified methods are owned ({hid_owned})')
hid_undefined = {n for n, _, k in hid_symbols if k == 1 and '11IOHIDDevice' in n}
require(hid_undefined <= set(hid_bindings), 'HID: unbound original imports: ' + ', '.join(sorted(hid_undefined - set(hid_bindings))))
hid_late = late(hid_obj, 'NativeHidInput.cpp')
# IOHIDEvent::ambientLightSensorEvent(time, level, four raw channels, options), which IOHIDDevice doesn't name: the one of the family's
# event constructors that stamps type 12 (mov w9, #0xc; mov w10, #0x1000 at +0x9c) and stores five integers from +0x10 of the data.
HID_LIGHT_EVENT = 0xfffffff0099fa3c0
hid_bindings['_native_hid_light_event'] = HID_LIGHT_EVENT
require('_native_hid_light_event' in {n for n, _, k in hid_symbols if k == 1}, 'NativeHidInput imports the light event constructor')
hid_undefined.add('_native_hid_light_event')
HID_DATA = {'__ZN11IOHIDDevice10gMetaClassE', '__ZTV11IOHIDDevice'}
hid_used = sorted(n for n in hid_bindings if n in hid_undefined)
(OUT / 'hid-bindings.S').write_text('.text\n' + ''.join(trampoline(n, hid_bindings[n]) for n in hid_used if n not in HID_DATA) +
                                    ''.join(f'.globl {n}\n.set {n}, {hid_bindings[n]:#x}\n' for n in hid_used if n in HID_DATA))
run(['xcrun', 'clang', '-target', TRIPLE, '-Werror', '-Wno-incompatible-sysroot', '-c', OUT / 'hid-bindings.S',
     '-o', OUT / 'hid-bindings.o'])
hid_probe_source = ROOT / 'kits/star2qlte/HidInputProbe.cpp'
compile_cpp(hid_probe_source, OUT / 'HidInputProbe.o')
print(f'star2qlte (24B156): NativeHidInput with {len(hid_owned)} owned, {len(hid_original)} original and {len(hid_native)} '
      f'IOService slots, {len(hid_used)} bindings')
members += [hid_late, OUT / 'hid-bindings.o', OUT / 'HidInputProbe.o']

# What sheng has and this board doesn't, as on 21H461 (build-gop-legacy-display.py's absent-weak.S): boot progress, the GPU frame
# trace and the Adreno fences, each answering "nothing there". Only the ones the members leave undefined and the UFS probe
# archive (linked beside this one) doesn't define.
STUBS = {
    '_boot_progress_prepare_scanout': '  mov w0, #1\n  ret\n', '_boot_progress_cancel_scanout': '  ret\n',
    '_boot_progress_stage': '  ret\n', '_boot_progress_pulse_anchor': '  mov w0, #0\n  ret\n',
    '_native_gpu_trace_enabled': '  mov w0, #0\n  ret\n', '_native_gpu_trace_record': '  ret\n',
    '_native_adreno_fences': '  str wzr, [x0]\n  str wzr, [x1]\n  mov w0, #1\n  ret\n',
    '_native_adreno_fences_detail': '  str wzr, [x0]\n  str wzr, [x1]\n  mov w0, #1\n  ret\n'}
defined, wanted = set(), set()
for member in members:
    for name, _, kind in symbols_of(member.read_bytes())[1]:
        (defined if kind & 0x0e == 0x0e else wanted if kind == 1 else set()).add(name)
probe_archive = ROOT / 'build/sdm845-ufs-probe/libSdm845UfsProbe.a'
require(probe_archive.exists(), 'build the UFS probe archive (build-sdm845-ufs-probe.py --fileset) first')
nm = run(['xcrun', 'nm', '-gU', probe_archive], text=True, stderr=subprocess.DEVNULL)
defined |= {line.split()[-1] for line in nm.splitlines() if len(line.split()) == 3}
stubbed = sorted(n for n in STUBS if n in wanted and n not in defined)
# The request layout the probe's rejection report reads: NativeLegacyDisplay.cpp defines it for macOS only, and 21H461's stub
# has iOS 17's; here the fixture's
layout = ''
if '_native_legacy_request_layout' in wanted and '_native_legacy_request_layout' not in defined:
    layout = ('.const\n.p2align 2\n.globl _native_legacy_request_layout\n_native_legacy_request_layout:\n  .long ' +
              ', '.join(str(R[k]) for k in ('rect0', 'rect1', 'masks', 'options', 'dims', 'surfaces')) + '\n')
    stubbed.append('_native_legacy_request_layout')
(OUT / 'absent-weak.S').write_text('.text\n' + ''.join(f'.globl {n}\n.p2align 2\n{n}:\n{STUBS[n]}' for n in stubbed if n in STUBS) + layout)
run(['xcrun', 'clang', '-target', TRIPLE, '-Werror', '-Wno-incompatible-sysroot', '-c', OUT / 'absent-weak.S', '-o', OUT / 'absent-weak.o'])
members.append(OUT / 'absent-weak.o')

archive = OUT / 'libNativeLegacyDisplay.late.a'
archive.unlink(missing_ok=True)
run(['xcrun', 'ar', 'rcs', archive, *members])
sources = [source, ROOT / 'drivers/GopFramebuffer/NativeLegacyRequest.h', probe_source, gop_source,
           ROOT / 'drivers/GopFramebuffer/NativeGOPWire.h', ABI_PATH, hid_source, hid_probe_source, HID_ABI_PATH]
(OUT / 'build-report.json').write_text(json.dumps(dict(
    # Relative to the tree, as build-xnu-4k-baseline.sh checks them before the link (UniXNU's own NativeHidInput.cpp lies above it)
    source_sha256={os.path.relpath(p, ROOT): sha(p) for p in sources if p.exists()},
    generated_abi_sha256=sha(OUT / 'OriginalLegacyFramebufferABI.h'), kernelcache_sha256=abi['kernelcache_sha256'],
    compiled_object_sha256=sha(obj), late_object_sha256=sha(display_late), archive_sha256=sha(archive),
    bindings={n: hex(bindings[n]) for n in used}, virtual_entries=len(slots), owned_entries=owned,
    original_entries=original, inherited_native_entries=native, stubbed_absent=stubbed,
    hid=dict(generated_abi_sha256=sha(OUT / 'OriginalHidDeviceABI.h'), compiled_object_sha256=sha(hid_obj),
             bindings={n: hex(hid_bindings[n]) for n in hid_used}, owned_entries=hid_owned, original_entries=hid_original,
             inherited_native_entries=hid_native),
    original_instructions_modified=False), indent=2) + '\n')
print(f'star2qlte (24B156): NativeLegacyDisplay with {len(owned)} owned, {len(original)} original and {len(native)} IOService slots, '
      f'{len(used)} bindings, stubs {stubbed or "none"}; {archive}')
