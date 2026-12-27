// S9+ M4, the iOS 27 (24B156) fileset kernel: stand-ins for the units build-sdm845-ufs-probe.py --fileset leaves out.
//
// The 21H461 archive also holds the GPU probe with its Adreno closure, which is bound to 21H461 kernelcache addresses, so it
// isn't in this archive yet. Sdm845UfsProbe still calls the GPU start; here it does nothing and says so once. The USB gadget
// (Sdm845Dwc3) is in this archive, bound to 24B156's AppleUSBXDCI (build-sdm845-ufs-probe.py --fileset). The touch and button units post into
// HidInputProbe.cpp's sinks, which build-gop-legacy-display-fileset.py links beside this archive with ShengHidInput.
#include <libkern/libkern.h>
#include <stdint.h>

extern "C" void native_keystore_probe (void);   // KeyStoreProbe.cpp, UniXNU's AppleKeyStoreState

// Sdm845UfsBlock's start calls this last, before the root mount. With no GPU probe, it's where the owned AppleKeyStore is
// published (offline-key-events=1 aks=1), which LegacyDisplayProbe.cpp's late probe does on 21H461: 24B156's usermanagerd sets
// up the primary user's AKS identity at every boot and goes to recovery without a key store (m4-ios27-root27).
#ifdef S9_GPU_PROBE
// M6: build-sdm845-ufs-probe.py --fileset --gpu links Sdm845GpuProbe.cpp, whose entry is renamed native_s9_gpu_probe_board; it
// runs first (it returns at once without s9gpu=), then the key store is published as before.
extern "C" void native_s9_gpu_probe_board (void);
// The GPU addon mount's counters (zzy-native-gpu-addon-mount.patch), which the probe logs. In this kernel the patch's code is
// under XNU_OWNER_DATA_MOUNT, which is off (launchd mounts Data from #30), so there is no addon mount: weak, and "none".
extern "C" {
__attribute__ ((weak)) volatile int native_gpu_addon_files = -1, native_gpu_addon_written = 0, native_gpu_addon_same = 0,
  native_gpu_addon_failed = 0, native_gpu_addon_error = 0, native_gpu_addon_stage = 0, native_gpu_addon_status = -1,
  native_gpu_addon2_stage = 0, native_gpu_addon2_status = -1;
}
#endif
extern "C" void native_s9_gpu_probe (void)
{
#ifdef S9_GPU_PROBE
  native_s9_gpu_probe_board ();
#else
  printf ("s9 fileset: no GPU probe in this kernel (M6)\n");
#endif
  native_keystore_probe ();
}

// AppleMobileFileIntegrity's GOT slot for PAGE_SHIFT_CONST is bound here instead (profiles/os/ios-27.2.1-24B156/
// fileset-24B156-symbols.json, "sites"). Its only reader is the CoreEntitlements DER iterator's stack check, error when
// (sp & ~(-1 << shift)) < 0x80 in 32 bits, which assumes stacks aligned to 1 << shift. This kernel's 16 KiB stacks sit
// 8 KiB into 16 KiB-aligned allocations, so a 16 KiB boundary is always mid-stack; 31 leaves only 128 bytes above a 2 GiB
// boundary. (The iOS 26 port's patch, vermeer-kernel-stack-shift.patch, isn't in this tree.)
extern "C" __attribute__((used)) const uint32_t unixnu_kernel_stack_shift = 31;

// iOS 27.2's Image4 kext (com.apple.security.Image4) imports four kernel functions that 24B156's kernel implements as TXM calls
// and that xnu-12377 doesn't have (its kernel_image4_* are the older API, and the GOT's name order rules all of them out).
// This kernel has no code signing monitor (code_signing_configuration says so), so each one answers ENOTSUP, as the native
// CSM-less paths do. The reviewed records in profiles/os/ios-27.2.1-24B156/fileset-24B156-symbols.json pair them:
//   0xfffffff00a739468 (TXM selector 0x34; Image4's start calls it once per object and ignores the result, then uncorks
//                       AppleImage4's userspace callers; without Image4 started, launchd's first AppleImage4 sysctl waits forever)
//   0xfffffff00a7394e0 (TXM selector 0x35, one argument; from an Image4UserClient method, result ignored)
//   0xfffffff00a73954c (four non-NULL pointers) and 0xfffffff00a739568 (two): Image4UserClient::objectLoad's supplemental root
//                       and local policy, only reached when code_signing_configuration reports a monitor
extern "C" int unixnu_image4_txm_object (uint32_t, const void *, const void *)
{
  printf ("s9 fileset: Image4 TXM object call (0x34): no code signing monitor, ENOTSUP\n");
  return 45;
}
extern "C" int unixnu_image4_txm_index (uint32_t)
{
  printf ("s9 fileset: Image4 TXM call (0x35): no code signing monitor, ENOTSUP\n");
  return 45;
}
extern "C" int unixnu_image4_txm_supplemental_root (const void *, size_t, const void *, size_t)
{
  return 45;
}
extern "C" int unixnu_image4_txm_local_policy (const void *, size_t)
{
  return 45;
}
