// SPDX-License-Identifier: BSD-2-Clause-Patent
// Sdm845GpuProbe: GPU milestone G0. How UEFI leaves the Adreno 630 and what feeds it, before a driver.
// Reads only (s9gpu=1), once, from Sdm845UfsBlock::start. Every stage is gated on the clocks and power
// domain its registers need, since a read of an unclocked block can hang the bus:
//
//   1. GCC (always readable): the GPU's branches, gcc_gpu_cfg_ahb_clk (0x71004, the register interface),
//      memnoc_gfx (0x7100c), snoc_dvm_gfx (0x71018), iref (0x8c010) and the GPLL0 votes (0x52004 bits 15, 16).
//   2. GPUCC (0x5090000), if cfg_ahb runs: PLL1 (0x100), the GMU clock's RCG (0x1120), the CX GMU and CXO
//      branches (0x1098, 0x109c), the CX and GX GDSCs (0x106c, 0x100c).
//   3. If the CX GDSC is on and the CX GMU clock runs: the GMU (0x506a000, Linux's a6xx_gmu.xml dword
//      offsets): CM3 reset and firmware state, HFI, the power state, the always-on counter; and, if memnoc_gfx
//      runs too, the GPU's SMMU (0x5040000): sCR0, the ID registers, its stream groups and the context banks they use.
//   4. With s9gpu=2, if the GX GDSC is on as well: the GPU (0x5000000, a6xx.xml): RBBM status, the CP ring and SQE, VBIF.
//
// s9gpu=3 (G1a) first powers the GMU's side up as Linux's a6xx_gmu_resume does, then reads as above:
//   GCC: the GPLL0 GPU votes (0x52004 bits 15, 16), memnoc_gfx, snoc_dvm_gfx and ddrss_gpu_axi (0x44038, voted);
//   GPUCC: the CX GDSC (wait values as Linux's gdsc_init, then SW_COLLAPSE cleared, PWR_ON polled), gmu_clk_src at
//   200 MHz (GPLL0 main div, source 6, divider 1.5), the CX GMU branch (wake/sleep 0xf, as gpucc-sdm845's probe) and CXO.
// Nothing is turned back off: the next boot starts from UEFI's state again. No firmware is loaded (G1b).
// Also reads cmd-db (AOP's command database, 0x85fe0000, 128 KiB) for the RPMh addresses of the gfx,
// mx and cx arcs, which the GMU needs for its votes (G1).
// Lines start "s9gpu:".
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IODeviceMemory.h>
#include <pexpert/pexpert.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <kern/cpu_number.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <mach/kmod.h>
#include <sys/vnode.h>
#include <sys/mount.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOPlatformExpert.h>
#include "NativeAdrenoRing.h"   // G3, from build/sdm845-ufs-probe/adreno-src (build-sdm845-ufs-probe.py)
#include "NativeAdrenoGpuContext.h"
#include "NativeAdrenoSubmit.h"
#include "NativeAdrenoTimer.h"
#include "NativeAdrenoUserClient.h"
#include "NativeAdrenoABI.h"
#include "S9Dark.h"
extern "C" IOReturn native_adreno_publish (NativeAdrenoVm *, NativeAdrenoSubmit *, NativeAdrenoRing *, const NativeAdrenoRingClock *,
                                           const NativeAdrenoTimer *, const NativeAdrenoAbiDeviceInfo *, uint32_t, uint32_t);
extern "C" uint32_t native_adreno_publish_stats (uint32_t *);
// Why the latest GPU connection was refused busy (NativeAdrenoPublish.cpp mount): [0] 1 no address space, 2 the core's open, 3 the
// window scope; [1] its IOReturn; [2] the queue base's high word; [3] failures so far.
extern "C" volatile uint32_t native_adreno_mount_fail[4] __attribute__ ((weak_import));
extern "C" volatile uint32_t native_adreno_vm_lost[4] __attribute__ ((weak_import));   // NativeAdrenoVm.cpp: process tables lost
extern "C" IOReturn native_adreno_test_prove_server () __attribute__ ((weak_import));
extern "C" volatile uint32_t native_adreno_recovery_late_fault[5] __attribute__ ((weak_import));
// 2026-12-11, the fault window: recoveries started on the hang check's 50 ms look at a latched FSR (NativeAdrenoPublish.cpp), and audits
// a table put off for a latched fault instead of failing (NativeAdrenoVm.cpp deferFault)
extern "C" volatile uint32_t native_adreno_recovery_early[5] __attribute__ ((weak_import));
extern "C" volatile uint32_t native_adreno_vm_deferred[3] __attribute__ ((weak_import));
extern "C" IOService *native_adreno_published_service ();
// What sheng's board and kernel give Adreno740 and this one doesn't. The driver imports each weakly and checks for it, but a static
// kernel link refuses an undefined weak import, so each is defined here to answer as if it were absent: no close notification for a
// pool view (it isn't tracked), no user mappings of a BO's pages found, the GPU's DCVS level always 0, and no export area for the
// render server's pipeline caches (zeta's answer too)
extern "C" kern_return_t iokit_physical_descriptor_close_notify (IOMemoryDescriptor *, void (*) (void *), void *) { return KERN_FAILURE; }
extern "C" unsigned int native_pmap_user_mappings (ppnum_t, void **, uint64_t *, char *) { return 0; }
extern "C" { volatile uint32_t native_gpu_dcvs[15]; }
extern "C" int boot_log_export_put (uint32_t, uint32_t, uint32_t, const void *, uint32_t) { return -1; }

extern "C" void native_s9_ufs_log_flush (void);   // Sdm845UfsProbe.cpp
extern "C" volatile uint32_t native_s9_camera_on, native_s9_camera_limit;   // Sdm845Camera.cpp, Sdm845Thermal.cpp
extern "C" volatile unsigned native_s9_cpu_bus;   // Sdm845Thermal.cpp: the bus level busy CPUs want
extern "C" unsigned native_s9_l3_force (int);
extern "C" unsigned native_s9_therm_cpu_mhz (unsigned);
extern "C" struct processor *thread_bind (struct processor *);
extern "C" struct processor *processor_array[];
extern "C" int get_preemption_level (void);
extern "C" void native_wdog_stop_after (unsigned seconds);   // Sdm845UfsProbe.cpp

namespace {

uintptr_t mapPhys (uint64_t phys, uint64_t length, IOMemoryMap **keep)
{
  *keep = nullptr;
  IODeviceMemory *memory = IODeviceMemory::withRange (phys, length);
  if (!memory) return 0;
  *keep = memory->map (kIOMapInhibitCache);
  memory->release ();
  return *keep ? (*keep)->getVirtualAddress () : 0;
}

uint32_t rd (uintptr_t base, unsigned offset)
{
  return *reinterpret_cast<volatile uint32_t *> (base + offset);
}

// A branch's CBCR: bit 0 enable, bit 31 CLK_OFF
const char *branch (uint32_t cbcr)
{
  return (cbcr & 0x80000000u) ? "off" : "on";
}

// A GDSCR: bit 31 PWR_ON, bit 0 SW_COLLAPSE
const char *gdsc (uint32_t gdscr)
{
  return (gdscr & 0x80000000u) ? "on" : "off";
}

// Waits spin on the clock: IODelay and IOSleep sleep on a timer, and this thread's timed sleeps never woke (m4-gpu3..6)
void spinUs (uint64_t us)
{
  uint64_t start = mach_absolute_time (), span;
  nanoseconds_to_absolutetime (us * NSEC_PER_USEC, &span);
  while (mach_absolute_time () - start < span) __asm__ volatile ("yield");
}

void wr (uintptr_t base, unsigned offset, uint32_t value)
{
  __asm__ volatile ("dsb sy" ::: "memory");
  *reinterpret_cast<volatile uint32_t *> (base + offset) = value;
  __asm__ volatile ("dsb sy" ::: "memory");
}

// Poll until (reg & mask) == want, up to us microseconds; true if it got there
bool pollBits (uintptr_t base, unsigned offset, uint32_t mask, uint32_t want, unsigned us)
{
  for (unsigned t = 0; t <= us; t += 10) {
    if ((rd (base, offset) & mask) == want) return true;
    spinUs (10);
  }
  return false;
}

// A branch on: set CLK_ENABLE (bit 0) and wait for CLK_OFF (bit 31) to clear
bool branchOn (uintptr_t base, unsigned offset, const char *name)
{
  wr (base, offset, rd (base, offset) | 1);
  const bool ok = pollBits (base, offset, 0x80000000u, 0, 500);
  IOLog ("s9gpu: power: %s %#x%s\n", name, rd (base, offset), ok ? "" : " (still off)");
  return ok;
}

bool powerUp (void)
{
  IOMemoryMap *gccMap, *ccMap;
  const uintptr_t gcc = mapPhys (0x100000, 0x1f0000, &gccMap);
  const uintptr_t cc = mapPhys (0x5090000, 0x9000, &ccMap);
  if (!gcc || !cc) {
    IOLog ("s9gpu: power: no mapping\n");
    if (gccMap) gccMap->release ();
    if (ccMap) ccMap->release ();
    return false;
  }
  bool ok = true;
  wr (gcc, 0x52004, rd (gcc, 0x52004) | (1u << 15) | (1u << 16));
  spinUs (50);
  IOLog ("s9gpu: power: GPLL0 GPU votes %#x\n", rd (gcc, 0x52004));
  // memnoc_gfx and snoc_dvm_gfx stay CLK_OFF while the CX GDSC is collapsed (m4-gpu1: both enabled, both off).
  // Linux's a6xx_gmu_resume powers CX first (runtime PM) and enables the clocks after: set the enables now, check them after CX.
  wr (gcc, 0x7100c, rd (gcc, 0x7100c) | 1);
  wr (gcc, 0x71018, rd (gcc, 0x71018) | 1);
  wr (gcc, 0x44038, rd (gcc, 0x44038) | 1);
  spinUs (50);
  IOLog ("s9gpu: power: before CX: memnoc_gfx %#x, snoc_dvm_gfx %#x, ddrss_gpu_axi %#x\n", rd (gcc, 0x7100c), rd (gcc, 0x71018),
         rd (gcc, 0x44038));
  if (ok) {
    // gdsc_init: EN_REST_WAIT 2, EN_FEW_WAIT 2, CLK_DIS_WAIT 8 (gpu_cx_gdsc's clk_dis_wait_val); then on
    uint32_t g = rd (cc, 0x106c);
    g = (g & ~0x00fff000u) | (0x2u << 20) | (0x2u << 16) | (0x8u << 12);
    wr (cc, 0x106c, g);
    wr (cc, 0x106c, g & ~1u);
    const bool on = pollBits (cc, 0x106c, 0x80000000u, 0x80000000u, 1000);
    IOLog ("s9gpu: power: CX GDSC %#x%s\n", rd (cc, 0x106c), on ? " (on)" : " (did not come on)");
    ok &= on;
  }
  if (ok) {
    branchOn (gcc, 0x7100c, "memnoc_gfx");   // reported, not required: the GMU registers need only cx_gmu; the SMMU stage checks it again
    branchOn (gcc, 0x71018, "snoc_dvm_gfx");
    IOLog ("s9gpu: power: ddrss_gpu_axi %#x\n", rd (gcc, 0x44038));
  }
  if (ok) {
    // gmu_clk_src: CFG source 6 (GPLL0 main div), divider field 2 (1.5), then CMD UPDATE (bit 0) and wait for it to clear
    wr (cc, 0x1124, (6u << 8) | 2u);
    wr (cc, 0x1120, rd (cc, 0x1120) | 1u);
    const bool updated = pollBits (cc, 0x1120, 1u, 0, 500);
    IOLog ("s9gpu: power: gmu_clk_src cmd %#x cfg %#x%s\n", rd (cc, 0x1120), rd (cc, 0x1124), updated ? "" : " (update stuck)");
    ok &= updated;
    wr (cc, 0x1098, (rd (cc, 0x1098) & ~0xff0u) | (0xfu << 8) | (0xfu << 4));
    ok &= branchOn (cc, 0x1098, "cx_gmu");
    ok &= branchOn (cc, 0x109c, "cxo");
    // m4-gpu20: the GMU firmware hangs in its delay routine (0x3d90: arms its timer at GMU dword 0x5026, waits for IRQ 2), so the
    // timer never ticks. GPUCC's other branches (downstream gpucc-sdm845, which mainline doesn't manage): log them all, then turn on
    // the always-on CXO (0x1004) and the sleep clock (0x1090) if they're off
    static const struct { const char *name; unsigned at; } others[] = {
      { "cxo_aon", 0x1004 }, { "gx_vsense", 0x1058 }, { "gx_qdss_tsctr", 0x105c }, { "gx_cxo", 0x1060 }, { "gx_gmu", 0x1064 },
      { "ahb", 0x1078 }, { "crc_ahb", 0x107c }, { "cx_qdss_at", 0x1080 }, { "cx_qdss_tsctr", 0x1084 }, { "cx_apb", 0x1088 },
      { "cx_snoc_dvm", 0x108c }, { "sleep", 0x1090 }, { "cx_qdss_trig", 0x1094 }, { "cx_gfx3d", 0x10a4 }, { "cx_gfx3d_slv", 0x10a8 },
      { "acd_cxo", 0x1164 }, { "acd_ahb", 0x1168 } };
    unsigned verbose = 0;
    PE_parse_boot_argn ("s9gpuverbose", &verbose, sizeof (verbose));
    if (verbose)
      for (auto &o : others) IOLog ("s9gpu: power: GPUCC %s (%#x) %#x (%s)\n", o.name, o.at, rd (cc, o.at), branch (rd (cc, o.at)));
    if (rd (cc, 0x1004) & 0x80000000u) branchOn (cc, 0x1004, "cxo_aon");
    if (rd (cc, 0x1090) & 0x80000000u) branchOn (cc, 0x1090, "sleep");
    // m4-gpu21: with the sleep clock on as well, the GMU still hung in its delay. cx_apb (0x1088) was still off
    if (rd (cc, 0x1088) & 0x80000000u) branchOn (cc, 0x1088, "cx_apb");
  }
  gccMap->release ();
  ccMap->release ();
  IOLog ("s9gpu: power: %s\n", ok ? "GMU side up" : "stopped");
  return ok;
}

void gccStage (bool *ahbOn, bool *busOn)
{
  IOMemoryMap *map;
  const uintptr_t gcc = mapPhys (0x100000, 0x1f0000, &map);
  if (!gcc) {
    IOLog ("s9gpu: GCC: no mapping\n");
    return;
  }
  IOLog ("s9gpu: GCC mapped\n");
  const uint32_t ahb = rd (gcc, 0x71004), memnoc = rd (gcc, 0x7100c), dvm = rd (gcc, 0x71018), iref = rd (gcc, 0x8c010),
                 vote = rd (gcc, 0x52004);
  IOLog ("s9gpu: GCC: cfg_ahb %#x (%s), memnoc_gfx %#x (%s), snoc_dvm_gfx %#x (%s), iref %#x (%s), GPLL0 votes gpu %u div %u\n",
         ahb, branch (ahb), memnoc, branch (memnoc), dvm, branch (dvm), iref, branch (iref), (vote >> 15) & 1, (vote >> 16) & 1);
  *ahbOn = !(ahb & 0x80000000u);
  *busOn = !(memnoc & 0x80000000u);
  map->release ();
}

void gpuccStage (bool *cxOn, bool *gxOn)
{
  IOMemoryMap *map;
  const uintptr_t cc = mapPhys (0x5090000, 0x9000, &map);
  if (!cc) {
    IOLog ("s9gpu: GPUCC: no mapping\n");
    return;
  }
  const uint32_t pllMode = rd (cc, 0x100), pllL = rd (cc, 0x104), pllAlpha = rd (cc, 0x108);
  const uint32_t rcgCmd = rd (cc, 0x1120), rcgCfg = rd (cc, 0x1124);
  const uint32_t gmuClk = rd (cc, 0x1098), cxo = rd (cc, 0x109c);
  const uint32_t cx = rd (cc, 0x106c), cxHw = rd (cc, 0x1540), gx = rd (cc, 0x100c), gxClamp = rd (cc, 0x1508);
  // Fabia PLL: mode bit 31 lock detect, bit 0 output enable; L and alpha give the rate (19.2 MHz x (L + alpha / 2^16))
  IOLog ("s9gpu: GPUCC: PLL1 mode %#x (%s), L %u alpha %#x (~%u MHz)\n", pllMode, (pllMode & 0x80000000u) ? "locked" : "unlocked",
         pllL & 0xffff, pllAlpha & 0xffff, (unsigned) ((192ull * ((pllL & 0xffff) * 65536ull + (pllAlpha & 0xffff))) / 655360ull));
  // RCG: CMD bit 31 ROOT_OFF; CFG bits 0-4 the divider (2 x div - 1), bits 8-10 the source
  IOLog ("s9gpu: GPUCC: gmu_clk_src cmd %#x (%s) cfg %#x (source %u, div %u/2)\n", rcgCmd, (rcgCmd & 0x80000000u) ? "root off" : "root on",
         rcgCfg, (rcgCfg >> 8) & 7, (rcgCfg & 0x1f) + 1);
  IOLog ("s9gpu: GPUCC: cx_gmu %#x (%s), cxo %#x (%s)\n", gmuClk, branch (gmuClk), cxo, branch (cxo));
  IOLog ("s9gpu: GPUCC: CX GDSC %#x (%s), hw ctrl %#x; GX GDSC %#x (%s), clamp %#x\n", cx, gdsc (cx), cxHw, gx, gdsc (gx), gxClamp);
  *cxOn = (cx & 0x80000000u) && !(gmuClk & 0x80000000u);
  *gxOn = (gx & 0x80000000u) != 0;
  map->release ();
}

void gmuStage (void)
{
  IOMemoryMap *map;
  const uintptr_t gmu = mapPhys (0x506a000, 0x30000, &map);
  if (!gmu) {
    IOLog ("s9gpu: GMU: no mapping\n");
    return;
  }
  auto g = [gmu] (unsigned dword) { return rd (gmu, dword << 2); };
  IOLog ("s9gpu: GMU: CM3 sysreset %#x, fw busy %#x, fw init result %#x, boot slumber option %#x\n", g (0x5000), g (0x501a),
         g (0x501c), g (0x23f8));
  IOLog ("s9gpu: GMU: HFI ctrl status %#x, version %#x, qtbl %#x; general7 %#x\n", g (0x5180), g (0x5181), g (0x5185), g (0x51cc));
  IOLog ("s9gpu: GMU: SPTPRAC pwr/clk status %#x, GX SPTPRAC control %#x, power counter enable %#x, keepalive %#x, IFPC ctrl %#x\n",
         g (0x50d0), g (0x81), g (0x5040), g (0x50c3), g (0x50c0));
  IOLog ("s9gpu: GMU: AO host irq %#x, CX busy %#x, AO spare %#x, always-on counter %#x\n", g (0x9305), g (0x930c), g (0x9316),
         g (0x5088));
  IOLog ("s9gpu: GMU: ITCM[0..3] %#x %#x %#x %#x, DTCM[0] %#x\n", g (0xc00), g (0xc01), g (0xc02), g (0xc03), g (0x1c00));
  map->release ();
}

void smmuStage (void)
{
  IOMemoryMap *map;
  const uintptr_t smmu = mapPhys (0x5040000, 0x10000, &map);
  if (!smmu) {
    IOLog ("s9gpu: SMMU: no mapping\n");
    return;
  }
  // m4-gpu2, m4-gpu9: one of these never returned. One at a time, the log copied to UFS before each.
  auto step = [smmu] (unsigned offset) {
    IOLog ("s9gpu: SMMU: reading %#x\n", offset);
    native_s9_ufs_log_flush ();   // m4-gpu9: DRAM lost everything over the reset, and nothing else copies while this runs
    IOLog ("s9gpu: SMMU: flushed\n");   // reaches UFS with the watchdog's next copy: tells a stalled read from a stalled flush
    const uint32_t value = rd (smmu, offset);
    IOLog ("s9gpu: SMMU: %#x = %#x\n", offset, value);
    return value;
  };
  // m4-gpu10, m4-gpu11: sCR0 (0x0 = 0x200626), sGFSR (0x400 = 0) and CBAR 0 (0x1000 = 0) read, but the ID registers (0x20,
  // 0x24) never return. Mainline Linux on this phone reads them (linux-s9plus/out/wifi-a: SMMUv2, stage 1 only, 5 stream
  // groups, 5 context banks, 48-bit VA to 36-bit IPA), so the layout is known without them: 4 KiB pages, the context banks
  // in the upper half of the 64 KiB window (0x8000 + 0x1000 n).
  const uint32_t cr0 = step (0x0);
  IOLog ("s9gpu: SMMU: sCR0 %#x (client pd %u, usfcfg %u), sGFSR %#x\n", cr0, cr0 & 1, (cr0 >> 10) & 1, rd (smmu, 0x400));
  step (0x800);   // SMR 0
  step (0xc00);   // S2CR 0
  for (unsigned i = 0; i < 5; i++) {
    const uint32_t smr = rd (smmu, 0x800 + 4 * i), s2cr = rd (smmu, 0xc00 + 4 * i), cbar = rd (smmu, 0x1000 + 4 * i);
    const unsigned type = (s2cr >> 16) & 3;
    IOLog ("s9gpu: SMMU: group %u: smr %#x (id %#x mask %#x%s), s2cr %#x (%s, cb %u); cbar %u %#x\n", i, smr, smr & 0x7fff,
           (smr >> 16) & 0x7fff, (smr & 0x80000000u) ? "" : ", invalid", s2cr,
           type == 0 ? "translate" : type == 1 ? "bypass" : "fault", s2cr & 0xff, i, cbar);
  }
  step (0x8000);   // CB 0 SCTLR
  for (unsigned cb = 0; cb < 5; cb++) {
    const unsigned at = 0x8000 + 0x1000 * cb;
    IOLog ("s9gpu: SMMU: cb %u: sctlr %#x (M %u), tcr %#x, ttbr0 %#x%08x, fsr %#x, far %#x%08x\n", cb, rd (smmu, at),
           rd (smmu, at) & 1, rd (smmu, at + 0x30), rd (smmu, at + 0x24), rd (smmu, at + 0x20), rd (smmu, at + 0x58),
           rd (smmu, at + 0x64), rd (smmu, at + 0x60));
  }
  map->release ();
}

void gpuStage (void)
{
  IOMemoryMap *map;
  const uintptr_t gpu = mapPhys (0x5000000, 0x40000, &map);
  if (!gpu) {
    IOLog ("s9gpu: GPU: no mapping\n");
    return;
  }
  auto r = [gpu] (unsigned dword) { return rd (gpu, dword << 2); };
  IOLog ("s9gpu: GPU: RBBM status %#x status1 %#x status3 %#x, int0 status %#x, clock cntl %#x, sw reset %#x\n", r (0x210), r (0x211),
         r (0x213), r (0x201), r (0xae), r (0x43));
  IOLog ("s9gpu: GPU: CP rb base %#x%08x cntl %#x rptr %#x wptr %#x, SQE base %#x%08x, hw fault %#x, protect cntl %#x, always-on %#x\n",
         r (0x801), r (0x800), r (0x802), r (0x806), r (0x807), r (0x831), r (0x830), r (0x821), r (0x84f), r (0x980));
  IOLog ("s9gpu: GPU: VBIF version %#x, xin halt %#x, UCHE gmem min %#x\n", r (0x3000), r (0x3080), r (0xe0b));
  map->release ();
}

uint32_t gGfxArc;   // cmd-db's gfx.lvl address, for the PDC's TCS commands (G1b)
// cmd-db's BCMs (8-byte aux: unit, width, VCD), for the GMU's DDR votes (G1c, s9gpubw)
struct Bcm { char id[9]; uint32_t addr, unit; uint16_t width; uint8_t vcd; };
Bcm gBcm[64];
unsigned gBcmCount;
unsigned gBwLevels;   // the BW table's levels when it has real DDR votes (0: the single off level)
const uint32_t kGpuMhz[8] = { 0, 257, 342, 414, 520, 596, 675, 710 };   // the GMU's perf table (G1c)
// The bus level for a GPU level: 257 342 414 MHz -> 1 2 3, 520 596 -> 4, 675 710 -> 5 (sdm845's OPP bandwidths); 0xff (no vote) with the
// single off level
const uint8_t kBwFor[8] = { 0, 1, 2, 3, 4, 4, 5, 5 };
IOLock *gDcvsLock;   // the governor and the start-up vote share the OOB
unsigned gGpuLevel;   // the GPU's DCVS level now (0: never voted)
extern uintptr_t gGmuCp;
// a6xx_gmu_set_freq's legacy path (the A630's GMU): DCVS_ACK_OPTION 0, DCVS_PERF_SETTING (3 << 28) | the perf table's index, the bus
// level in DCVS_BW_SETTING, then OOB DCVS_SET (set bit 23, ack 31, clear 31). Returns whether the GMU acked; *ret is DCVS_RETURN.
// gmu is the GMU window the probe maps (HOST2GMU_INTR_SET at dword 0x5194)
bool dcvsVote (uintptr_t gmu, unsigned level, uint32_t *bwIndex, uint32_t *ret, unsigned *us)
{
  if (gDcvsLock) IOLockLock (gDcvsLock);
  auto g = [gmu] (unsigned d) { return rd (gmu, d << 2); };
  auto gw = [gmu] (unsigned d, uint32_t v) { wr (gmu, d << 2, v); };
  const uint32_t cpuBus = native_s9_cpu_bus, wantBus = cpuBus > kBwFor[level] ? cpuBus : kBwFor[level];
  const uint32_t bw = gBwLevels > wantBus ? wantBus : gBwLevels > kBwFor[level] ? kBwFor[level] : 0xff;
  gw (0x23fc, 0);                          // GMU_DCVS_ACK_OPTION
  gw (0x23fd, (3u << 28) | level);         // GMU_DCVS_PERF_SETTING
  gw (0x23fe, bw);                         // GMU_DCVS_BW_SETTING
  gw (0x5194, 1u << 23);                   // OOB DCVS_SET
  unsigned t = 0;
  for (; t < 10000 && !(g (0x5192) & (1u << 31)); t += 20) spinUs (20);
  const bool acked = (g (0x5192) & (1u << 31)) != 0;
  gw (0x5191, 1u << 31);
  gw (0x5194, 1u << 31);                   // OOB DCVS clear
  if (bwIndex) *bwIndex = bw;
  if (ret) *ret = g (0x23ff);              // GMU_DCVS_RETURN
  if (us) *us = t;
  if (gDcvsLock) IOLockUnlock (gDcvsLock);
  return acked;
}
// cmd-db's level tables (aux data, little-endian u16 RPMh levels) for gfx.lvl, mx.lvl and cx.lvl: the GMU's votes (G1c)
uint16_t gArc[3][16];
unsigned gArcCount[3];

void cmdDbStage (void)
{
  IOMemoryMap *map;
  const uintptr_t db = mapPhys (0x85fe0000, 0x20000, &map);
  if (!db) {
    IOLog ("s9gpu: cmd-db: no mapping\n");
    return;
  }
  const uint8_t *b = reinterpret_cast<const uint8_t *> (db);
  const uint32_t version = rd (db, 0), magic = rd (db, 4);
  if (magic != 0x0c0330dbu) {
    IOLog ("s9gpu: cmd-db: version %#x, magic %#x (not cmd-db)\n", version, magic);
    map->release ();
    return;
  }
  // struct cmd_db_header: version, magic, rsc_hdr[8] (16 bytes each: slv_id, header_offset, data_offset, cnt, version), checksum,
  // reserved, then data. Entries (24 bytes: id[8], priority[2], addr, len, offset) start at data + header_offset.
  const unsigned data = 8 + 8 * 16 + 8;
  unsigned shown = 0;
  for (unsigned s = 0; s < 8; s++) {
    const uint8_t *h = b + 8 + 16 * s;
    const unsigned slv = h[0] | h[1] << 8, hoff = h[2] | h[3] << 8, cnt = h[6] | h[7] << 8;
    if (!cnt) continue;
    (void) slv;
    for (unsigned e = 0; e < cnt; e++) {
      const unsigned at = data + hoff + 24 * e;
      if (at + 24 > 0x20000) break;
      const uint8_t *ent = b + at;
      char id[9];
      for (unsigned k = 0; k < 8; k++) id[k] = (ent[k] >= 0x20 && ent[k] < 0x7f) ? (char) ent[k] : 0;
      id[8] = 0;
      {
        const uint32_t addr = rd (db, at + 16);
        const unsigned len = ent[20] | ent[21] << 8, aoff = ent[22] | ent[23] << 8, doff = h[4] | h[5] << 8;
        if ((addr >> 16) == 5 && len == 8 && gBcmCount < 64 && data + doff + aoff + 8 <= 0x20000) {
          const uint8_t *aux = b + data + doff + aoff;
          Bcm &c = gBcm[gBcmCount++];
          memcpy (c.id, id, 9); c.addr = addr; c.unit = aux[0] | aux[1] << 8 | aux[2] << 16 | uint32_t (aux[3]) << 24;
          c.width = uint16_t (aux[4] | aux[5] << 8); c.vcd = aux[6];
        }
      }
      // The arcs the GMU votes on, and anything else GPU-ish
      if (!strncmp (id, "gfx.lvl", 8) || !strncmp (id, "mx.lvl", 8) || !strncmp (id, "cx.lvl", 8) || !strncmp (id, "ebi.lvl", 8) ||
          !strncmp (id, "gpu", 3) || !strncmp (id, "gx", 2)) {
        const uint32_t addr = rd (db, at + 16);
        const unsigned len = ent[20] | ent[21] << 8, aoff = ent[22] | ent[23] << 8, doff = h[4] | h[5] << 8;
        IOLog ("s9gpu: cmd-db: %s: addr %#x, aux %u bytes\n", id, addr, len);
        if (!strncmp (id, "gfx.lvl", 8)) gGfxArc = addr;
        const int arc = !strncmp (id, "gfx.lvl", 8) ? 0 : !strncmp (id, "mx.lvl", 8) ? 1 : !strncmp (id, "cx.lvl", 8) ? 2 : -1;
        if (arc >= 0 && len <= 32 && data + doff + aoff + len <= 0x20000) {
          const uint8_t *aux = b + data + doff + aoff;
          char line[160];
          unsigned n = 0, used = 0;
          for (; n < len / 2; n++) {
            gArc[arc][n] = uint16_t (aux[2 * n] | aux[2 * n + 1] << 8);
            used += snprintf (line + used, sizeof (line) - used, " %u", gArc[arc][n]);
          }
          gArcCount[arc] = n;
          IOLog ("s9gpu: cmd-db: %s levels:%s\n", id, line);
        }
        shown++;
      }
    }
  }
  IOLog ("s9gpu: cmd-db: version %#x, %u GPU-related entries\n", version, shown);
  IOLog ("s9gpu: cmd-db: %u BCMs\n", gBcmCount);
  map->release ();
}


// ---- G1b (s9gpu=4): the GMU's firmware, as Linux's a6xx_gmu_rpmh_init, a6xx_gmu_fw_start and a6xx_gmu_start do for the A630 ----

extern "C" const uint8_t s9_a630_gmu[], s9_a630_gmu_end[];   // gmu-firmware.S: out/firmware/a630_gmu.bin, empty without it

// Before a step that may stall the bus (the SMMU's ID registers did): the line, on UFS first
void phase (const char *what)
{
  IOLog ("s9gpu: G1b: %s\n", what);
  native_s9_ufs_log_flush ();
}

void cleanRange (const void *start, size_t bytes)
{
  uintptr_t a = reinterpret_cast<uintptr_t> (start) & ~uintptr_t (63);
  const uintptr_t end = reinterpret_cast<uintptr_t> (start) + bytes;
  for (; a < end; a += 64) __asm__ volatile ("dc civac, %0" ::"r"(a) : "memory");
  __asm__ volatile ("dsb sy" ::: "memory");
}

// The GMU's memory: one 64 KiB buffer at its address 0x60000000. The firmware wants a dummy page there (Linux:
// a6xx_gmu_memory_probe); the HFI queues, the log and the debug region follow.
uint64_t gGmuPa;   // the buffer's physical address
const uint32_t kGmuIova = 0x60000000, kHfiOff = 0x4000, kLogOff = 0x8000, kDebugOff = 0xc000, kGmuBytes = 0x10000;

// SID 5 (the GMU, mainline's `iommus = <&adreno_smmu 5>`) through context bank 0, stage 1, its own 3-level table:
// L1[1] -> L2, L2[0x100] -> L3 (VA 0x60000000), L3[0..15] -> the buffer. Returns the buffer's CPU address, or null.
unsigned gQhdr = 6;
unsigned gLevel;   // s9gpu
bool gGmuCached = false;
// Clean and invalidate the GMU buffer from the CPU's caches (a no-op for the write-combined alias)
void gmuSync (const uint8_t *buf) { if (gGmuCached) cleanRange (buf, kGmuBytes); }

uint8_t *gmuMemory (uintptr_t smmu, IOBufferMemoryDescriptor **keep)
{
  const size_t bytes = 3 * 4096 + kGmuBytes;
  IOBufferMemoryDescriptor *mem = IOBufferMemoryDescriptor::inTaskWithOptions (
    kernel_task, IOOptionBits (kIODirectionInOut) | IOOptionBits (kIOMemoryPhysicallyContiguous) | IOOptionBits (kIOMemoryMapperNone),
    bytes, 4096);
  if (!mem) return nullptr;
  uint8_t *base = static_cast<uint8_t *> (mem->getBytesNoCopy ());
  const uint64_t pa = mem->getPhysicalSegment (0, nullptr, kIOMemoryMapperNone);
  bzero (base, bytes);
  uint64_t *l1 = reinterpret_cast<uint64_t *> (base), *l2 = l1 + 512, *l3 = l2 + 512;
  const uint64_t dataPa = pa + 3 * 4096;
  gGmuPa = dataPa;
  // Normal non-cacheable (MAIR attribute 0 = 0x44), access flag, read/write at EL1 and EL0, as the display's table
  const uint64_t attrs = (1ULL << 10) | (1ULL << 6);
  l1[1] = (pa + 4096) | 3;
  l2[(kGmuIova - 0x40000000) >> 21] = (pa + 2 * 4096) | 3;
  // s9gpunomap=1: leave the level 3 table empty, so any access the GMU makes faults in context bank 0 with its address in FAR
  // (m4-gpu15..17: the GMU wrote nothing and read nothing, and nothing faulted)
  unsigned noMap = 0;
  PE_parse_boot_argn ("s9gpunomap", &noMap, sizeof (noMap));
  if (!noMap)
    for (unsigned i = 0; i < kGmuBytes / 4096; i++) l3[i] = (dataPa + i * 4096ULL) | attrs | 3;
  else
    IOLog ("s9gpu: G1b: s9gpunomap=1: the GMU's buffer is not mapped; any GMU access faults\n");
  // The HFI queue table (a6xx_hfi_init): table header, two queue headers (command, and the legacy response queue id 4)
  uint32_t *t = reinterpret_cast<uint32_t *> (base + 3 * 4096 + kHfiOff);
  // s9gpuqhdr=<dwords>: where the queue headers start (Linux: 6). m4-gpu29b: the GMU's queue pointer was 0x60004018 but it never wrote
  // the header; moving the headers shows whether that pointer came from reading this table
  PE_parse_boot_argn ("s9gpuqhdr", &gQhdr, sizeof (gQhdr));
  t[0] = 0; t[1] = gQhdr * 4 + 2 * 48; t[2] = gQhdr; t[3] = 48 / 4; t[4] = 2; t[5] = 2;
  for (unsigned q = 0; q < 2; q++) {
    uint32_t *h = t + gQhdr + 12 * q;
    h[0] = 1; h[1] = kGmuIova + kHfiOff + 0x1000 * (q + 1); h[2] = (10u << 8) | (q ? 4u : 0u); h[3] = 4096 / 4;
    h[6] = 1; h[7] = 1; h[8] = 1;
  }
  cleanRange (base, bytes);
  // The debug region goes to the firmware in HFI's INIT message (dbg_buffer_addr), which G1b doesn't send yet
  IOLog ("s9gpu: G1b: tables at %#llx, buffer at %#llx (GMU %#x: hfi +%#x, log +%#x, debug +%#x)\n", (unsigned long long) pa,
         (unsigned long long) dataPa, kGmuIova, kHfiOff, kLogOff, kDebugOff);
  // Context bank 0 (0x8000): stage 1, 64-bit, TCR T0SZ 32 (4 GiB, the walk starts at level 1), 4 KiB granule, no TTBR1
  const uintptr_t cb = smmu + 0x8000;
  wr (cb, 0x0, 0);
  wr (cb, 0x20, uint32_t (pa)); wr (cb, 0x24, uint32_t (pa >> 32));
  wr (cb, 0x10, 5U | (7U << 15));
  wr (cb, 0x30, 32U | (1U << 23));
  wr (cb, 0x38, 0x44);
  wr (cb, 0x58, rd (cb, 0x58));                // clear any old fault
  wr (smmu, 0x1000, 1U << 16);                 // CBAR 0: stage 1 translation, stage 2 bypass
  wr (smmu, 0x1800, 1U);                       // CBA2R 0: VA64
  wr (cb, 0x618, 0); wr (cb, 0x7f0, 0);        // TLBIALL, TLBSYNC
  for (unsigned spin = 0; spin < 100000 && (rd (cb, 0x7f4) & 1); spin++) {}
  wr (cb, 0x0, 1U | (1U << 5) | (1U << 6));    // SCTLR: M, CFRE, CFIE (a fault terminates)
  wr (smmu, 0xc00, 0);                         // S2CR 0: translate, context bank 0
  wr (smmu, 0x800, 0x80000000u | 5u);          // SMR 0: valid, stream 5, mask 0
  IOLog ("s9gpu: G1b: SMMU: smr0 %#x s2cr0 %#x cbar0 %#x cba2r0 %#x; cb0 sctlr %#x ttbr0 %#x tcr %#x fsr %#x\n", rd (smmu, 0x800),
         rd (smmu, 0xc00), rd (smmu, 0x1000), rd (smmu, 0x1800), rd (cb, 0x0), rd (cb, 0x20), rd (cb, 0x30), rd (cb, 0x58));
  *keep = mem;
  // m4-gpu31: through a write-combined alias the CPU read back its own queue writes but the GMU never saw them (nor we its), even with
  // INIT queued before the CM3 ran: a mismatched alias of cacheable memory. s9gpuwc=1 keeps that alias; by default HFI goes through
  // the cacheable mapping with dc civac around every access (gmuSync)
  unsigned useWc = 0;
  PE_parse_boot_argn ("s9gpuwc", &useWc, sizeof (useWc));
  if (!useWc) { gGmuCached = true; return base + 3 * 4096; }
  IOMemoryMap *wc = mem->createMappingInTask (kernel_task, 0, kIOMapAnywhere | kIOMapWriteCombineCache);
  if (!wc) return nullptr;
  return reinterpret_cast<uint8_t *> (wc->getVirtualAddress ()) + 3 * 4096;
}

// ---- G2 (s9gpu=5): the command processor, as Linux's a6xx hw_init: SQE microcode, the ring buffer, CP_ME_INIT ----

extern "C" const uint8_t s9_a630_sqe[], s9_a630_sqe_end[];
// The GPU's own buffer, at GPU address 0x40000000 through context bank 1 (stream 0, the GPU's): the SQE microcode, an 8 KiB ring and
// a scratch page the CP writes to
const uint32_t kGpuVa = 0x40000000, kRbOff = 0x8000, kRbBytes = 0x2000, kScratchOff = 0xc000, kGpuBytes = 0x10000;
const uint32_t kFenceOff = kScratchOff + 0x800, kFenceBytes = 0x100;   // G3a: NativeAdrenoRing's fence page (msm_rbmemptrs)

// G3a: NativeAdrenoRing's callbacks. Registers are dword indices into the GPU's window; the ring and fence page are in the cacheable
// buffer, so publishing cleans them to DRAM and acquiring cleans and invalidates them (dc civac, as gmuSync)
NativeAdrenoRing gRing;
uintptr_t gRingGpu;
int ringWrite (void *, uint32_t reg, uint32_t value) { wr (gRingGpu, reg << 2, value); return 0; }
int ringRead (void *, uint32_t reg, uint32_t *value) { *value = rd (gRingGpu, reg << 2); return 0; }
int ringBarrier (void *) { __asm__ volatile ("dsb sy" ::: "memory"); return 0; }
int ringPublish (void *, const volatile uint32_t *words, size_t bytes) { cleanRange (const_cast<const uint32_t *> (words), bytes); return 0; }
int ringAcquire (void *, volatile uint32_t *words, size_t bytes) { cleanRange (const_cast<const uint32_t *> (words), bytes); return 0; }
uint64_t ringNow (void *)
{
  uint64_t ns = 0;
  absolutetime_to_nanoseconds (mach_absolute_time (), &ns);
  return ns / 1000;
}
// The ring's pause while it waits (ring space, a fence, idle). m4-gpu56: once backboardd's Turnip ran, a backboardd thread stayed on
// its core in the kernel for over 655 ms, and another one's task_restartable_ranges_synchronize (the ObjC runtime's) panicked waiting
// for it. A pause that can block now gives the core up (IOSleep, 1 ms), so a long wait in a user's call no longer holds a CPU
int ringIdle (void *)
{
  if (ml_get_interrupts_enabled () && get_preemption_level () == 0) IOSleep (1);
  else spinUs (20);
  return 0;
}

// ---- G3b (s9gpu=7): Adreno740's GPU context, the published accelerator and one kernel-side user-client round ----

uint32_t pkt7 (uint32_t op, uint32_t count);

// The GPU SMMU for the driver's ArmSmmu4K kit. A CPU read of this SMMUv2's ID registers stalls (m4-gpu10/11), so ID0-ID2 come from
// what mainline Linux printed on this phone: SMMUv2, stage 1 only, stream matching with 5 groups, 5 banks (none stage-2 only),
// non-coherent walks (IDR0.CTTW clear, as the DT has no dma-coherent), page sizes 0x61311000 (the 4K and 64K granules),
// 48-bit VA (UBS) to 36-bit (IAS, and OAS, which the kit takes as the output size). 4 KiB pages and an 8-page global space put
// bank n at 0x8000 + 0x1000 n, as the probe has always found it. Everything else goes to the hardware
constexpr uint32_t kSmmuId0 = (1U << 30) | (1U << 27) | (15U << 9) | 5;     // S1TS, SMS, NUMSIDB 15, NUMSMRG 5
constexpr uint32_t kSmmuId1 = (2U << 28) | 5;                               // PAGESIZE 4K, NUMPAGENDXB 2, NUMS2CB 0, NUMCB 5
constexpr uint32_t kSmmuId2 = (1U << 14) | (1U << 12) | (5U << 8) | (1U << 4) | 1;   // PTFS 64K and 4K, UBS 48, OAS 36, IAS 36
volatile uint8_t *gSmmuBase;
int smmuRead32 (void *, size_t off, uint32_t *v)
{
  if (off == 0x20) *v = kSmmuId0;
  else if (off == 0x24) *v = kSmmuId1;
  else if (off == 0x28) *v = kSmmuId2;
  else *v = *reinterpret_cast<volatile uint32_t *> (gSmmuBase + off);
  return 0;
}
int smmuRead64 (void *, size_t off, uint64_t *v) { *v = *reinterpret_cast<volatile uint64_t *> (gSmmuBase + off); return 0; }
// m4-gpu48: the stream routes' writes didn't read back, so every SMR and S2CR write is logged with its readback
int smmuWrite32 (void *, size_t off, uint32_t v)
{
  *reinterpret_cast<volatile uint32_t *> (gSmmuBase + off) = v;
  if (off >= 0x800 && off < 0xc20) {
    __asm__ volatile ("dsb sy" ::: "memory");
    IOLog ("s9gpu: G3: smmu %s%u <- %#x, reads %#x\n", off < 0xc00 ? "SMR" : "S2CR", unsigned ((off & 0x3ff) / 4), v,
           *reinterpret_cast<volatile uint32_t *> (gSmmuBase + off));
  }
  return 0;
}
int smmuWrite64 (void *, size_t off, uint64_t v) { *reinterpret_cast<volatile uint64_t *> (gSmmuBase + off) = v; return 0; }
int smmuBarrier (void *) { __asm__ volatile ("dsb sy" ::: "memory"); return 0; }
ArmSmmu4KIo gSmmuIo;
IOMemoryMap *gCtxMaps[5];

void ctxProgress (uint32_t step) { IOLog ("s9gpu: G3: GPU context step %u\n", step); native_s9_ufs_log_flush (); }

// The context on bank 1, ASID 1: SMR slot 1 for stream 0 (the GPU's, mainline `iommus = <&adreno_smmu 0>`), the only route (see
// below). Bank 0 and SMR 0 stay the GMU's. Then the CPU views of the five CP buffers
bool gpuContext (uintptr_t smmu, uint8_t **sqeCpu, uint64_t *sqeVa, uint8_t **ringCpu, uint64_t *ringVa, size_t *ringBytes,
                 uint8_t **fenceCpu, uint64_t *fenceVa, size_t *fenceBytes, uint8_t **scratchCpu, uint64_t *scratchVa)
{
  gSmmuBase = reinterpret_cast<volatile uint8_t *> (smmu);
  gSmmuIo = { nullptr, 0x10000, smmuRead32, smmuRead64, smmuWrite32, smmuWrite64, smmuBarrier };
  static NativeAdrenoGmuContextReport q;
  phase ("G3: GPU context bring-up");
  // One route by default: slot 1, stream 0. m4-gpu49: a second (slot 2, stream 1) failed, because the firmware dropped the SMR2 write
  // (it read 0) and then the S2CR writes of fault type (Linux's arm-smmu-qcom.c knows that one). s9gpuslot2/s9gpusid2 add another
  unsigned slot2 = 1, sid2 = 0;
  PE_parse_boot_argn ("s9gpuslot2", &slot2, sizeof (slot2));
  PE_parse_boot_argn ("s9gpusid2", &sid2, sizeof (sid2));
  IOLog ("s9gpu: G3: SMMU before: sCR0 %#x; SMR0-4 %#x %#x %#x %#x %#x; S2CR0-4 %#x %#x %#x %#x %#x; routes slot 1 stream 0, slot %u stream %u\n",
         rd (smmu, 0), rd (smmu, 0x800), rd (smmu, 0x804), rd (smmu, 0x808), rd (smmu, 0x80c), rd (smmu, 0x810), rd (smmu, 0xc00),
         rd (smmu, 0xc04), rd (smmu, 0xc08), rd (smmu, 0xc0c), rd (smmu, 0xc10), slot2, sid2);
  const IOReturn ctx = NativeAdrenoGpuContextBringupIo (&gSmmuIo, 1, 1, 1, 0, slot2, sid2, ctxProgress, &q);
  IOLog ("s9gpu: G3: GPU context %#x: step %u, output bits %u, input bits %u; program %u phase %u writes %u enabled %u mismatch %#x; "
         "routes %u phase %u verified %u; spans %u ttbr0 %#llx; smr %#x s2cr %#x sctlr %#x\n", ctx, q.step, q.output_bits,
         NativeAdrenoGpuContextInputBits (), q.program_status, q.program_phase, q.program_writes, q.program_enabled, q.mismatch,
         q.route_status, q.route_phase, q.routes_verified, q.spans, (unsigned long long) q.ttbr0, q.smr, q.s2cr, q.sctlr);
  IOLog ("s9gpu: G3: SMMU after: SMR1 %#x SMR2 %#x S2CR1 %#x S2CR2 %#x CBAR1 %#x; cb1 sctlr %#x tcr %#x fsr %#x; sGFSR %#x\n",
         rd (smmu, 0x804), rd (smmu, 0x808), rd (smmu, 0xc04), rd (smmu, 0xc08), rd (smmu, 0x1004), rd (smmu, 0x9000),
         rd (smmu, 0x9030), rd (smmu, 0x9058), rd (smmu, 0x48));
  native_s9_ufs_log_flush ();
  if (ctx) return false;
  NativeAdrenoGpuBuffer b[GpuBufferCount];
  const IOReturn got = NativeAdrenoGpuContextBuffers (b);
  if (got) { IOLog ("s9gpu: G3: GPU context buffers %#x\n", got); return false; }
  uint8_t *cpu[5] = {};
  for (unsigned i = 0; i < 5; i++) {
    IODeviceMemory *m = IODeviceMemory::withRange (b[i].physical, b[i].bytes);
    if (m) { gCtxMaps[i] = m->map (kIOMapAnywhere | kIOMapWriteCombineCache); m->release (); }
    if (!gCtxMaps[i]) { IOLog ("s9gpu: G3: buffer %u (%#llx) not mapped\n", i, (unsigned long long) b[i].physical); return false; }
    cpu[i] = reinterpret_cast<uint8_t *> (gCtxMaps[i]->getVirtualAddress ());
    IOLog ("s9gpu: G3: buffer %u: physical %#llx, %#llx bytes, GPU %#llx\n", i, (unsigned long long) b[i].physical,
           (unsigned long long) b[i].bytes, (unsigned long long) b[i].iova);
  }
  *sqeCpu = cpu[0]; *sqeVa = b[0].iova;
  *ringCpu = cpu[1]; *ringVa = b[1].iova; *ringBytes = b[1].bytes;
  *fenceCpu = cpu[2]; *fenceVa = b[2].iova; *fenceBytes = b[2].bytes;
  *scratchCpu = cpu[4]; *scratchVa = b[4].iova;
  return true;
}

// The accelerator over the running CP, as sheng and zeta publish theirs: the submit object on the context's VM and the ring, the
// timer on CP_ALWAYS_ON_COUNTER, and the device facts Turnip reads (a6xx_catalog.c's A630: chip id 0x06030001, 1 MiB of GMEM; the
// UCHE GMEM window and trap base hw_init programs; UBWC as a6xx_calc_ubwc_config's defaults: highest bank bit 15, swizzle 6 (levels
// 2 and 3), four channels, UBWC 2.0; msm's per-process VA from 4 GiB to the end of the bank's aperture)
NativeAdrenoSubmit gSubmit;
NativeAdrenoTimer gTimer;
NativeAdrenoAbiDeviceInfo gDeviceInfo = { 0x06030001u, 0x100000u, 0x100000ull, 0x1fffffffff000ull, GpuClientVaStart, 0, 15, 6, 0, 2,
                                          NativeAdrenoDeviceClientIova, 0 };
// G3c: CP_ALWAYS_ON_COUNTER (0x980) read 4586286 on every read in m4-gpu51. Linux's A630 reads it only inside a GMU PERFCOUNTER OOB
// vote (a6xx_gmu_get_timestamp); the GMU's own always-on counter is GMU_ALWAYS_ON_COUNTER_L/H (dwords 0x5088/0x5089, the driver's
// byte offsets 0x14220/0x14224 for NativeAdrenoTimeGmu). timeProbe samples both, with and without the vote, and picks the source
uintptr_t gTimerGmu;
bool gTimerVote;
uint32_t gmuOob (bool set)
{
  // legacy (a630) PERFCOUNTER bits: set 17, ack 25, clear 25 (a6xx_gmu_oob_bits)
  if (!set) { wr (gTimerGmu, 0x5194 << 2, 1u << 25); return 0; }
  wr (gTimerGmu, 0x5194 << 2, 1u << 17);
  unsigned us = 0;
  for (; us < 10000 && !(rd (gTimerGmu, 0x5192 << 2) & (1u << 25)); us += 10) spinUs (10);
  const uint32_t info = rd (gTimerGmu, 0x5192 << 2);
  wr (gTimerGmu, 0x5191 << 2, 1u << 25);
  return (info & (1u << 25)) ? us + 1 : 0;
}
int timerRead (void *, uint32_t reg, uint32_t *value)
{
  if (reg >= 0x1000) { *value = rd (gTimerGmu, reg); return 0; }   // NativeAdrenoTimeGmu: a byte offset in the GMU's space
  if (gTimerVote) gmuOob (true);
  *value = rd (gRingGpu, reg << 2);
  if (gTimerVote) gmuOob (false);
  return 0;
}
const NativeAdrenoTimeIo gTimerIo { nullptr, timerRead };
uint32_t timeProbe ()
{
  auto cp = [] { return (uint64_t (rd (gRingGpu, 0x981 << 2)) << 32) | rd (gRingGpu, 0x980 << 2); };
  auto ao = [] { return (uint64_t (rd (gTimerGmu, 0x5089 << 2)) << 32) | rd (gTimerGmu, 0x5088 << 2); };
  const uint64_t cp0 = cp (), ao0 = ao ();
  spinUs (1000);
  const uint64_t cp1 = cp (), ao1 = ao ();
  const uint32_t acked = gmuOob (true);
  const uint64_t cp2 = cp ();
  spinUs (1000);
  const uint64_t cp3 = cp ();
  gmuOob (false);
  IOLog ("s9gpu: G3c: over 1 ms: CP always-on %llu -> %llu (+%lld), GMU always-on %llu -> %llu (+%lld); with the PERFCOUNTER vote "
         "(%s after %u us) CP %llu -> %llu (+%lld); power counter enable %#x, RBBM_PERFCTR_CNTL %#x\n", (unsigned long long) cp0,
         (unsigned long long) cp1, (long long) (cp1 - cp0), (unsigned long long) ao0, (unsigned long long) ao1, (long long) (ao1 - ao0),
         acked ? "acked" : "not acked", acked ? acked - 1 : 0, (unsigned long long) cp2, (unsigned long long) cp3,
         (long long) (cp3 - cp2), rd (gTimerGmu, 0x5040 << 2), rd (gRingGpu, 0x500 << 2));
  unsigned pick = 2;   // s9gputime: 0 the GMU counter, 1 the CP counter, 2 (default) the first that moves
  PE_parse_boot_argn ("s9gputime", &pick, sizeof (pick));
  if (pick == 2) {
    if (ao1 != ao0) pick = 0;
    else if (cp1 != cp0) pick = 1;
    else if (cp3 != cp2) { pick = 1; gTimerVote = true; }
    else pick = 1;
  }
  IOLog ("s9gpu: G3c: timer source %s%s\n", pick ? "CP_ALWAYS_ON_COUNTER" : "GMU_ALWAYS_ON_COUNTER", gTimerVote ? " inside the vote" : "");
  return pick ? NativeAdrenoTimeCp : NativeAdrenoTimeGmu;
}
IOReturn wcall (IOUserClient *uc, uint32_t method, const void *in, void *out)
{
  IOExternalMethodArguments a {};
  a.version = kIOExternalMethodArgumentsCurrentVersion;
  a.selector = method;
  const size_t is = NativeAdrenoUserClient::inputSize (method), os = NativeAdrenoUserClient::outputSize (method);
  a.structureInput = is ? in : nullptr;
  a.structureInputSize = uint32_t (is);
  a.structureOutput = os ? out : nullptr;
  a.structureOutputSize = uint32_t (os);
  return uc->externalMethod (method, &a, nullptr, nullptr, nullptr);
}

// zeta's clientRound (sheng's wrapperRound) on the current ABI: the path a Metal process takes, minus the Mach trap. Open with the
// plugin's type, the queries, two 4 KiB BOs mapped at 4 GiB + 16 KiB (the kernel connection has no window) with CPU views through clientMemoryForType,
// three CP_MEM_WRITEs in one framed submission, the fence wait, the timestamp, then clientClose. Returns the dwords that match (of 4:
// three written, one left alone), or -1; each step's result is logged
extern "C" { extern volatile uint32_t native_gpu_restart[8], native_adreno_recovery[8]; }
extern "C" { extern volatile uint32_t native_adreno_recover_trace[4]; }   // NativeAdrenoSubmit.cpp: where recover() stopped
extern "C" volatile uint32_t native_adreno_stall_stages_off __attribute__ ((weak_import));
// hang = true (s9gpuhangtest, the recovery check): the IB is a CP_WAIT_REG_MEM for a value the target never holds, then a CP_MEM_WRITE
// that must not run. The driver's hangcheck should find it hung, gpuRestart reset the GPU, and the job retire as failed (its fence
// reached, the target untouched) while the other clients' jobs are replayed. A second job of the same client waits behind it (a
// CP_MEM_WRITE of 0x600dbe11 to target word 2): the restart puts the kernel's table back, so its replay has to switch to this
// client's table again (g5l: that switch failed, recover() stopped at step 5 and the GPU stayed dead). It must run.
int clientRound (IOService *svc, unsigned round, bool hang = false)
{
  int n = 0;
  auto step = [&] (const char *what, IOReturn s) {
    IOLog ("s9gpu: G3: round %u step %d %s: %#x\n", round, n++, what, s);
    return !s;
  };
  IOUserClient *uc = nullptr;
  if (!step ("open", svc->newUserClient (kernel_task, nullptr, 0x4147, nullptr, &uc)) || !uc) return -1;
  NativeAdrenoAbiParams params {};
  step ("query", wcall (uc, NativeAdrenoMethodQuery, nullptr, &params));
  NativeAdrenoAbiDeviceInfo info {};
  step ("device info", wcall (uc, NativeAdrenoMethodGetDeviceInfo, nullptr, &info));
  IOLog ("s9gpu: G3: round %u: abi %u, %u input and %u output bits, max BO %#llx; chip %#x gmem %#x at %#llx, VA %#llx + %#llx\n", round,
         params.abi_version, params.input_bits, params.output_bits, (unsigned long long) params.max_bo_bytes, info.chip_id,
         info.gmem_bytes, (unsigned long long) info.gmem_base, (unsigned long long) info.va_start, (unsigned long long) info.va_size);
  int matched = -1;
  NativeAdrenoAbiBoAlloc alloc { 4096, 12, 0 };
  NativeAdrenoAbiBoAllocReply ib {}, tgt {};
  IOMemoryDescriptor *desc[2] = {};
  IOMemoryMap *maps[2] = {};
  if (step ("alloc IB", wcall (uc, NativeAdrenoMethodBoAlloc, &alloc, &ib)) &&
      step ("alloc target", wcall (uc, NativeAdrenoMethodBoAlloc, &alloc, &tgt))) {
    // Above 4 GiB (GpuClientVaStart): m4-gpu50's 0x10004000 (sheng's older round) is inside the kernel table's first preemption
    // record (0x10000000 + 4192 KiB), so the map was refused as overlapping (kIOReturnBusy)
    const uint64_t ibIova = GpuClientVaStart + 0x4000, tgtIova = GpuClientVaStart + 0x5000;
    NativeAdrenoAbiBoMap mapIb { ib.handle, ibIova, 1, 0, 2, 0 }, mapTgt { tgt.handle, tgtIova, 3, 0, 2, 0 };
    NativeAdrenoAbiBoMapReply mr {};
    NativeAdrenoAbiBoCpuMap cmIb { ib.handle }, cmTgt { tgt.handle };
    NativeAdrenoAbiBoCpuMapReply crIb {}, crTgt {};
    if (step ("map IB", wcall (uc, NativeAdrenoMethodBoMap, &mapIb, &mr)) &&
        step ("map target", wcall (uc, NativeAdrenoMethodBoMap, &mapTgt, &mr)) &&
        step ("CPU map IB", wcall (uc, NativeAdrenoMethodBoCpuMap, &cmIb, &crIb)) &&
        step ("CPU map target", wcall (uc, NativeAdrenoMethodBoCpuMap, &cmTgt, &crTgt))) {
      IOOptionBits opt[2] = {};
      const uint32_t tokens[2] = { crIb.token, crTgt.token };
      bool mapped = true;
      for (int i = 0; i < 2; i++) {
        const IOReturn s = uc->clientMemoryForType (tokens[i], &opt[i], &desc[i]);
        if (s || !desc[i]) { step ("clientMemoryForType", s ? s : kIOReturnError); mapped = false; continue; }
        maps[i] = desc[i]->createMappingInTask (kernel_task, 0, opt[i]);
        if (!maps[i]) { step ("CPU mapping", kIOReturnNoMemory); mapped = false; }
      }
      if (mapped) {
        volatile uint32_t *iw = reinterpret_cast<volatile uint32_t *> (maps[0]->getVirtualAddress ());
        volatile uint32_t *tw = reinterpret_cast<volatile uint32_t *> (maps[1]->getVirtualAddress ());
        for (unsigned i = 0; i < 1024; i++) tw[i] = 0xdeadbeef;
        const uint32_t values[3] = { 0x0badc0deu, 0xfeed0001u + round, 0x600d0003u };
        if (hang) {
          // s9gpuhangfault=1: the wait polls GPU address 0, which no table maps (a CP read that faults, as g5l's FAR 0), for the fault check
          static unsigned hangFault = ~0u;
          if (hangFault == ~0u) { hangFault = 0; PE_parse_boot_argn ("s9gpuhangfault", &hangFault, sizeof (hangFault)); }
          const uint64_t pollIova = hangFault >= 1 ? 0 : tgtIova;
          iw[0] = pkt7 (0x3c, 5);                                      // CP_WAIT_REG_MEM: WRITE_EQ, POLL_MEMORY
          iw[1] = 3u | (1u << 4); iw[2] = uint32_t (pollIova); iw[3] = uint32_t (pollIova >> 32);
          iw[4] = 0x12345678u; iw[5] = 0xffffffffu; iw[6] = 0x10;      // REF (never written), MASK, DELAY_LOOP_CYCLES
          iw[7] = pkt7 (0x3d, 3);                                      // CP_MEM_WRITE, only if the wait ever ended
          iw[8] = uint32_t (tgtIova + 4); iw[9] = uint32_t (tgtIova >> 32); iw[10] = 0x0badbad0u;
          iw[11] = pkt7 (0x10, 0);                                     // CP_NOP: 12 dwords, as the plain round
          iw[16] = pkt7 (0x3d, 3);                                     // the follow-up job (IB at +64): CP_MEM_WRITE
          iw[17] = uint32_t (tgtIova + 8); iw[18] = uint32_t (tgtIova >> 32); iw[19] = 0x600dbe11u;
        }
        for (unsigned i = 0; i < 3 && !hang; i++) {
          iw[i * 4] = pkt7 (0x3d, 3);                                  // CP_MEM_WRITE
          iw[i * 4 + 1] = uint32_t (tgtIova + i * 4); iw[i * 4 + 2] = uint32_t (tgtIova >> 32); iw[i * 4 + 3] = values[i];
        }
        __asm__ volatile ("dsb sy" ::: "memory");
        static NativeAdrenoAbiSubmit submit;
        bzero (&submit, sizeof (submit));
        submit.buffer_count = 1;
        submit.buffers[0] = { ib.handle, ibIova, 12 * 4 };
        NativeAdrenoAbiSubmitReply sr {}, sr2 {};
        if (step ("submit", wcall (uc, NativeAdrenoMethodSubmit, &submit, &sr))) {
          IOReturn second = kIOReturnNotReady;
          if (hang) {
            submit.buffers[0] = { ib.handle, ibIova + 64, 4 * 4 };
            second = wcall (uc, NativeAdrenoMethodSubmit, &submit, &sr2);
            step ("submit follow-up", second);
          }
          // s9gpuhangfault=2 (g5p): once the fault is latched, the render server's table proves the bank, as its every 64th map or
          // unmap does; it fails, backboardd loses its device and launchd starts another, which must get a device again
          static unsigned hangFault2 = ~0u;
          if (hangFault2 == ~0u) { hangFault2 = 0; PE_parse_boot_argn ("s9gpuhangfault", &hangFault2, sizeof (hangFault2)); }
          if (hang && hangFault2 == 2 && &native_adreno_test_prove_server) {
            uint32_t fsr = 0;
            unsigned waited_ms = 0;
            for (; waited_ms < 2000; waited_ms += 5) {
              fsr = rd (reinterpret_cast<uintptr_t> (gSmmuBase), 0x9058);
              if (fsr & 0x1fe) break;
              IOSleep (5);
            }
            const IOReturn proved = (fsr & 0x1fe) ? native_adreno_test_prove_server () : kIOReturnNotReady;
            // since 2026-12-11 the proof puts itself off for a latched fault (NativeAdrenoVm deferFault): 0 and "put off 1" is the pass
            IOLog ("s9gpu: hang test: fault latched after %u ms (cb1 fsr %#x); the render server's table proved the bank: %#x; tables lost "
                   "%u, audits put off %u\n", waited_ms, fsr, proved, &native_adreno_vm_lost ? native_adreno_vm_lost[0] : 0,
                   &native_adreno_vm_deferred ? native_adreno_vm_deferred[0] : 0);
          }
          NativeAdrenoAbiWaitFence wait { second ? sr.fence : sr2.fence, hang ? 10000000000ull : 2000000000ull };
          const IOReturn waited = wcall (uc, NativeAdrenoMethodWaitFence, &wait, nullptr);
          step ("wait fence", waited);
          __asm__ volatile ("dsb sy" ::: "memory");
          matched = hang ? (tw[0] == 0xdeadbeef) + (tw[1] == 0xdeadbeef) + (tw[2] == 0x600dbe11u) + 1 :
                           (tw[0] == values[0]) + (tw[1] == values[1]) + (tw[2] == values[2]) + (tw[3] == 0xdeadbeef);
          if (hang)
            IOLog ("s9gpu: hang test: fences %llu, %llu waited %#x; target %#x %#x (want 0xdeadbeef: the job never ran past its wait), %#x "
                   "(want 0x600dbe11: the follow-up was replayed on its table); restarts %u (failed step %u status %#x), driver hangs %u "
                   "restarts %u failed %u replayed %u guilty %u; recovery trace step %u (%#x); RBBM status %#x\n",
                   (unsigned long long) sr.fence, (unsigned long long) sr2.fence, waited, tw[0], tw[1], tw[2], native_gpu_restart[0],
                   native_gpu_restart[1], native_gpu_restart[2], native_adreno_recovery[0], native_adreno_recovery[1],
                   native_adreno_recovery[2], native_adreno_recovery[5], native_adreno_recovery[6], native_adreno_recover_trace[0],
                   native_adreno_recover_trace[1], rd (gRingGpu, 0x210 << 2));
          IOLog ("s9gpu: G3: round %u: fence %llu; target %#x %#x %#x %#x (want %#x %#x %#x 0xdeadbeef): %d of 4; CP rptr %#x wptr %#x, "
                 "RBBM status %#x, CP hw fault %#x, cb1 fsr %#x far %#x%08x\n", round, (unsigned long long) sr.fence, tw[0], tw[1],
                 tw[2], tw[3], values[0], values[1], values[2], matched, rd (gRingGpu, 0x806 << 2), rd (gRingGpu, 0x807 << 2),
                 rd (gRingGpu, 0x210 << 2), rd (gRingGpu, 0x821 << 2), rd (reinterpret_cast<uintptr_t> (gSmmuBase), 0x9058),
                 rd (reinterpret_cast<uintptr_t> (gSmmuBase), 0x9064), rd (reinterpret_cast<uintptr_t> (gSmmuBase), 0x9060));
        }
        NativeAdrenoAbiTimestamp ts {};
        step ("timestamp", wcall (uc, NativeAdrenoMethodGetTimestamp, nullptr, &ts));
        IOLog ("s9gpu: G3: round %u: GPU timestamp %llu\n", round, (unsigned long long) ts.ticks);
      }
    }
  }
  for (auto *m : maps) if (m) m->release ();
  for (auto *d : desc) if (d) d->release ();
  step ("close", uc->clientClose ());
  uc->release ();
  native_s9_ufs_log_flush ();
  return matched;
}

// G3c: the GPU interrupt. SPI 300 (sdm845.dtsi's gpu node, IRQ_TYPE_LEVEL_HIGH) is INTID 332, attached through ArmCpu as sheng's
// GpuPowerProbe does. The handler is a6xx_irq's start: read RBBM_INT_0_STATUS and clear it through RBBM_INT_CLEAR_CMD before the EOI
// so the level line drops, then hand the word to the driver (native_adreno_gpu_interrupt asks for its completion pass on bit 20 or 8).
// A line that keeps firing with nothing to clear masks the GPU's interrupts rather than hold the CPU. s9gpuirq=0 leaves it polled
extern "C" IOReturn armcpu_spi_attach (uint32_t intid, bool edge, void (*handler) (void *), void *context, uint32_t *readback,
                                       uint64_t *router);
extern "C" void native_adreno_gpu_interrupt (uint32_t status);
extern "C" { extern volatile uint64_t native_adreno_fence_wake[8], native_adreno_wait_outer[5]; extern volatile uint32_t native_adreno_recovery[8], native_adreno_recovery_fault[5]; }
extern "C" { extern volatile uint32_t native_adreno_unstick[15]; }
// The display's side (NativeLegacyDisplay.cpp): native_legacy_direct [9] swaps held for the GPU, [11] longest wait (us), [12] waits
// that reached 250 ms; native_legacy_swapstat [0] swaps validated, [9] flips, [11] retired
extern "C" { extern volatile uint32_t native_legacy_direct[14], native_legacy_swapstat[16]; }   // the stall handler: [0] kicks, [4] bus drains, [5]/[6] acks
// m4-gpu57: CP_HW_ERROR (bit 9) with CP_INTERRUPT_STATUS 1 (OPCODE_ERROR) stays asserted once the CP has stopped, so the level line
// fired 576655 times and held CPU 0. As a6xx_cp_hw_err_irq does, the first one records CP_INTERRUPT_STATUS, the SQE's possible
// opcode (CP_SQE_STAT_ADDR 1, then CP_SQE_STAT_DATA) and where the CP was (IB1 base and remaining size, the ring's read pointer);
// then the GPU's CP_HW_ERROR and HANG_DETECT (bit 23) are masked, since nothing restarts the CP yet
volatile uint32_t gIrqCount, gIrqSeen, gIrqEmpty, gCpErr[8], gIrqOther[11], gIrqStorm;
unsigned gSqeStat;
// m4-gpu76: after the CP error the display held the compositor's swap for the GPU's fence, IOMFB cancelled its swaps after 5 s, and
// the cancel panicked in the legacy display's unimplemented leaf 345. Nothing restarts the CP yet, so the first CP error marks it
// stopped (NativeAdreno-zz-gpu-stopped.patch): the display's fence query then answers nothing outstanding. s9gpustopped=0 leaves it
extern "C" volatile uint32_t native_adreno_gpu_stopped;
unsigned gMarkStopped = 1;
void gpuIrq (void *)
{
  const uint32_t status = rd (gRingGpu, 0x201 << 2);                  // RBBM_INT_0_STATUS
  if (status) wr (gRingGpu, 0x37 << 2, status);                         // RBBM_INT_CLEAR_CMD
  if ((status & ((1u << 9) | (1u << 23))) && !gCpErr[0]) {
    // m4-gpu58/59 hard-hung with CP_SQE_STAT and CP_IB1 read here (and for HANG_DETECT, while the CP may still run); only the
    // registers m4-gpu57's monitor read safely are read now (s9gpusqestat=1 puts the SQE's opcode read back, on CP_HW_ERROR only)
    gCpErr[1] = rd (gRingGpu, 0x823 << 2);                              // CP_INTERRUPT_STATUS
    if ((status & (1u << 9)) && (gCpErr[1] & 1) && gSqeStat) {   // OPCODE_ERROR only, as a6xx_cp_hw_err_irq
      wr (gRingGpu, 0x908 << 2, 1);                                     // CP_SQE_STAT_ADDR
      gCpErr[2] = rd (gRingGpu, 0x909 << 2);                            // CP_SQE_STAT_DATA: the possible opcode
    }
    gCpErr[6] = rd (gRingGpu, 0x806 << 2);                              // CP_RB_RPTR
    gCpErr[7] = rd (gRingGpu, 0x821 << 2);                              // CP_HW_FAULT
    gCpErr[0] = status;
    if (gMarkStopped) native_adreno_gpu_stopped = 1;
    wr (gRingGpu, 0x38 << 2, rd (gRingGpu, 0x38 << 2) & ~((1u << 9) | (1u << 23)));   // RBBM_INT_0_MASK
  }
  gIrqCount = gIrqCount + 1;
  gIrqSeen = gIrqSeen | status;
  gIrqEmpty = status ? 0 : gIrqEmpty + 1;
  if (gIrqEmpty > 100000) wr (gRingGpu, 0x38 << 2, 0);                  // RBBM_INT_0_MASK: a storm
  // m4-gpu58: the phone died within 2 s of Turnip's first submit, with no panic. Any other source that keeps firing (the same
  // non-fence status 1000 times in a row) is masked too, and the first such word is kept with the UCHE and SMMU state
  const uint32_t other = status & ~((1u << 20) | (1u << 8));
  static uint32_t last, repeats;
  repeats = other && other == last ? repeats + 1 : 0;
  last = other;
  if (other && !gIrqOther[0]) {
    gIrqOther[0] = status; gIrqOther[1] = rd (gRingGpu, 0x210 << 2);   // RBBM_STATUS
    gIrqOther[2] = rd (gRingGpu, 0x823 << 2);                           // CP_INTERRUPT_STATUS
    const uintptr_t cb = reinterpret_cast<uintptr_t> (gSmmuBase) + 0x9000;   // the monitor reads these safely (m4-gpu57)
    gIrqOther[3] = rd (cb, 0x58); gIrqOther[4] = rd (cb, 0x64); gIrqOther[5] = rd (cb, 0x60);   // cb1 FSR, FAR hi, lo
    // The fault check (m4-ios27-g5k/g5l: which block read FAR, under which table): cb1 FSYNR0, FSYNR1 (its low byte is the GPU
    // client, a6xx_fault_block), the global CBFRSYNRA1 (SMMU page 1, 0x400 + 4 * bank) and the bank's TTBR0 lo, hi
    gIrqOther[6] = rd (cb, 0x68); gIrqOther[7] = rd (cb, 0x6c);
    gIrqOther[8] = rd (reinterpret_cast<uintptr_t> (gSmmuBase), 0x1404);
    gIrqOther[9] = rd (cb, 0x20); gIrqOther[10] = rd (cb, 0x24);
  }
  if (repeats > 1000) {
    wr (gRingGpu, 0x38 << 2, rd (gRingGpu, 0x38 << 2) & ~other);
    gIrqStorm = gIrqStorm | other;
    repeats = 0;
  }
  native_adreno_gpu_interrupt (status);
}

// G3c step 2 (s9gpumetal=1): the Metal plugin. The keys Metal's discovery reads on the accelerator (the IOAcceleratorES match is
// aliased to this service), and the one process whose opens the kernel grants in place of the sandbox verdict
// (zzw-native-adreno-sandbox-grant.patch), as zeta's zeta-gpu-metal=1 and sheng's publishMetal set them. The bundle comes from the
// payload's GPU addon (gpu-addon=1). Without NativeAdrenoMetal.publish the plugin only runs its tests in backboardd: the raw userspace
// test (NativeAdrenoUserTest.h), then NativeTurnipSmoke.h. Their progress comes back as markers (opens of type 0x4147xxxx), counted
// in NativeAdrenoPublish.cpp's native_adreno_metal_diag (this is its layout), which metalMonitor logs as it changes
extern "C" {
struct NativeAdrenoMetalDiag {
  uint32_t opens, busy, bad, closes, reports, property_reads, foreign_opens, foreign_type, name_reads, calls, last_selector, last_status,
    ext_entries, ext_selector, ext_status, ext_in, ext_out, tunnel_calls, probes, sel_bits[8], mb_maps, mb_calls, marks_total, marks[16],
    chk_macf, chk_res, chk_type, type_pass_lo, type_pass_hi, attach_status, inflight, inflight_since_calls, forced_unmaps;
  char opener[3][17], reader[3][17], name_reader[17], starter[3][17], report[64], report2[64];
  uint32_t grants;
};
extern NativeAdrenoMetalDiag native_adreno_metal_diag;
}
// zzy-native-gpu-addon-mount.patch's counters: the payload addon's files (-1 none), written, already equal, failed and the last error;
// then each mount's stage (5: mounted, and both a sealed and the owner's entry show through) and status: Extensions, LaunchDaemons
extern "C" {   // kern_exec.c's, so C names
extern volatile int native_gpu_addon_files, native_gpu_addon_written, native_gpu_addon_same, native_gpu_addon_failed,
  native_gpu_addon_error, native_gpu_addon_stage, native_gpu_addon_status, native_gpu_addon2_stage, native_gpu_addon2_status;
}
// The registry accelerator Metal's discovery matches: IOServiceMatching("IOAcceleratorES") finds AGXAccelerator
// (NativeAdrenoAccelerator.cpp, staged by build-sdm845-ufs-probe.py), not the published NativeAdrenoGpu (m4-gpu55: backboardd ran
// and read nothing of it). sheng's publishMetal: load IOGPUFamily, check its IOAcceleratorES metaclass (136 bytes), run the class's
// initializer between preModLoad and postModLoad, then create it with the two Metal keys and the sandbox grant, on the platform.
// Stages: 1 kext load asked, 2 parent found, 3 own class registered, 4 object made, 5 registered
extern "C" void native_adreno_accelerator_static_init (void) __asm__ ("__GLOBAL__sub_I_NativeAdrenoAccelerator.cpp");
extern "C" IOService *native_adreno_accelerator_allocate (void);
extern "C" unsigned native_adreno_accelerator_instance_size (void);
extern "C" kern_return_t OSKextLoadKextWithIdentifier (const char *);
extern "C" kmod_info_t g_kernel_kmod_info;
unsigned publishMetal (int *status)
{
  *status = OSKextLoadKextWithIdentifier ("com.apple.iokit.IOGPUFamily");
  if (*status) return 1;
  const OSSymbol *name = OSSymbol::withCString ("IOAcceleratorES");
  const OSMetaClass *parent = name ? OSMetaClass::getMetaClassWithName (name) : nullptr;
  OSSafeReleaseNULL (name);
  if (!parent || parent->getClassSize () != 136) { *status = kIOReturnNotFound; return 1; }
  void *handle = OSMetaClass::preModLoad (g_kernel_kmod_info.name);
  if (!handle) { *status = kIOReturnNoResources; return 2; }
  native_adreno_accelerator_static_init ();
  *status = OSMetaClass::postModLoad (handle);
  if (*status) return 2;
  if (native_adreno_accelerator_instance_size () != 136) { *status = kIOReturnInvalid; return 3; }
  IOService *accelerator = native_adreno_accelerator_allocate ();
  if (!accelerator) { *status = kIOReturnNoMemory; return 3; }
  if (!accelerator->init ()) { accelerator->release (); *status = kIOReturnError; return 3; }
  accelerator->setProperty ("MetalPluginName", "NativeAdrenoMetal");
  accelerator->setProperty ("MetalPluginClassName", "NativeAdrenoMetalDevice");
  // The processes the kernel's grant (zzw-native-adreno-sandbox-grant.patch) lets open the GPU in place of the sandbox, which names
  // no class of this driver. backboardd alone left every other Metal client refused ("IOUC AGXDeviceUserClient failed MACF"):
  // the wallpaper's poster extensions, WidgetRenderer_D, iconservicesagent and mediaserverd, so the home screen had no wallpaper
  // and blank white widgets (m4-gpu120). Names as the kernel keeps them (16 characters at most); s9gpugrant=<list> overrides.
  static char grant[512] = "backboardd,WidgetRenderer_D,PosterBoard,CollectionsPoste,PhotosPosterProv,AegirPoster,KaleidoscopePost,"
                           "GradientPosterEx,EmojiPosterExten,UnityPosterExten,iconservicesagen,mediaserverd";
  PE_parse_boot_argn ("s9gpugrant", grant, sizeof (grant));
  accelerator->setProperty ("NativeSandboxGrantProcess", grant);
  IOLog ("s9gpu: the GPU granted to %s\n", grant);
  if (!accelerator->attach (IOService::getPlatform ())) { accelerator->release (); *status = kIOReturnNotAttached; return 4; }
  accelerator->registerService ();
  *status = 0;
  return 5;
}

// After the CP error: the words of the unfinished job's buffers (NativeAdreno-peek-job.patch), for the Mac to decode against
// adreno_pm4.xml (scripts/decode-ib-dump.py). Each IB1 of the oldest active job, then the IB2s and draw-state groups they name
// (CP_INDIRECT_BUFFER 0x3f, _PFD 0x37, _CHAIN 0x57, CP_SET_DRAW_STATE 0x43), at most kDumpWords words in all, 16 to a line:
// "s9gpu: ibdump <buffer> <iova> <dwords>" then "s9gpu: ibw <buffer> <index> <words...>". The CP's IB registers come last, since
// m4-gpu58/59 hung with them read from the interrupt
extern "C" IOReturn native_adreno_job_ibs (uint32_t fence, uint32_t *found, uint32_t *ibs, uint64_t *iovas, uint32_t *dwords,
                                           uint32_t max, bool unlocked);
extern "C" IOReturn native_adreno_peek_job (uint32_t fence, uint64_t iova, uint32_t *out, uint32_t count, bool unlocked);
// m4-gpu70: the driver's lock stayed taken for over 30 s after the CP error (a fence wait pausing with it held), so after
// 10 busy tries the dump reads without it
unsigned gDumpBusy;
IOReturn peekRetry (uint32_t fence, uint64_t iova, uint32_t *out, uint32_t count)
{
  IOReturn status = kIOReturnBusy;
  for (unsigned i = 0; i < 100 && status == kIOReturnBusy; i++)
    if ((status = native_adreno_peek_job (fence, iova, out, count, gDumpBusy >= 10)) == kIOReturnBusy) IOSleep (10);
  return status;
}
// m4-gpu72: a client's BO has no kernel mapping, so the VM reads its words through the board's DRAM reader
// (native_adreno_dram_read32), which this board had not set: the peek answered kIOReturnUnsupported. This one maps the page
// uncached (one page kept at a time) and is installed only for the dump
extern "C" int (*native_adreno_dram_read32) (uint64_t physical, uint32_t *value);
IOMemoryMap *gDumpMap;
uint64_t gDumpPage = ~0ull;
uintptr_t gDumpVirt;
int dumpRead32 (uint64_t physical, uint32_t *value)
{
  if (physical & 3) return -1;
  const uint64_t page = physical & ~0xfffull;
  if (page != gDumpPage) {
    OSSafeReleaseNULL (gDumpMap);
    gDumpPage = ~0ull;
    if (!(gDumpVirt = mapPhys (page, 0x1000, &gDumpMap))) return -1;
    gDumpPage = page;
  }
  *value = *reinterpret_cast<volatile uint32_t *> (gDumpVirt + (physical & 0xfff));
  return 0;
}

// m4-gpu77: the CP's IB (12 dwords at 0x100000000) read all zeros from DRAM, and a zero is no A6XX packet header: OPCODE_ERROR.
// So the dump reads the first 64 words of each IB a second time through the kernel's cacheable physical map (ml_phys_read_word),
// which sees a line another CPU still holds dirty: words there but zeros in DRAM mean the client's command words were in a CPU cache
// when the GPU fetched them. "s9gpu: ibc <buffer> <index> <words>", with the driver's write-combine audit and coherence sample
extern "C" unsigned int ml_phys_read_word (vm_offset_t);
// m4-gpu80: those words were 0 through the cacheable map too, so where do the client's go? NativeAdreno-zz-page-check.patch
extern "C" IOReturn native_adreno_page_check (uint32_t fence, uint64_t target, uint64_t *out, uint32_t count);
// m4-gpu81: the IB's page held zeros in the client's own view too. Turnip's IB trace (NativeAdreno-zz-tu-trace.patch, and the note in
// Mesa's tu_knl_darwin.cc darwin_submit_add_entries): per IB, the pid, then n, GPU address lo/hi, bytes, BO handle, CPU-map token,
// the CPU pointer lo/hi the command stream wrote through, the BO's GPU base lo, offset, size, and the first 16 words at the pointer
extern "C" { extern volatile uint32_t native_adreno_tu_trace[64][31], native_adreno_tu_trace_count; }
void logTuTrace (unsigned s, bool all = false)
{
  // Rows (the note's word k is r[k + 1]): word 0 is the tag; 0..11 an IB at submit, 0x100|n a command-stream entry as tu_cs_add_entry
  // closes it, 0x200|n a command-stream BO as tu_cs_add_bo maps it (m4-gpu84: where Turnip's words go)
  static uint32_t seen;
  const uint32_t count = native_adreno_tu_trace_count;
  if (all) seen = count > 64 ? count - 64 : 0;
  if (count - seen > 64) seen = count - 64;
  for (; seen != count; seen++) {
    const volatile uint32_t *r = native_adreno_tu_trace[seen & 63];
    char words[16 * 9 + 1] = {};
    for (unsigned k = 0; k < 16; k++) snprintf (words + strlen (words), sizeof words - strlen (words), " %08x", r[12 + k]);
    const uint32_t tag = r[1];
    if (tag < 0x100)
      IOLog ("s9gpu: metal %u s: tu ib #%u pid %u: gpu %#llx bytes %u, handle %u token %u, cpu %#llx (bo %#x + %#x of %#x), last %08x; words%s\n",
             s, tag, r[0], (unsigned long long) r[2] | (unsigned long long) r[3] << 32, r[4], r[5], r[6],
             (unsigned long long) r[7] | (unsigned long long) r[8] << 32, r[9], r[10], r[11], r[28], words);
    else
      IOLog ("s9gpu: metal %u s: tu cs %s #%u pid %u: handle %u token %u, ptr %#llx map %#llx, %#x %#x %#x %#x; words%s\n", s,
             (tag >> 8) == 1 ? "entry" : "bo", tag & 0xff, r[0], r[2], r[3], (unsigned long long) r[4] | (unsigned long long) r[5] << 32,
             (unsigned long long) r[6] | (unsigned long long) r[7] << 32, r[8], r[9], r[10], r[11], words);
  }
}
extern "C" { extern volatile uint32_t native_adreno_wc_audit[6], native_adreno_wc_distrusted, native_adreno_coherence[8]; }
int cachedRead32 (uint64_t physical, uint32_t *value)
{
  if (physical & 3) return -1;
  *value = ml_phys_read_word (static_cast<vm_offset_t> (physical));
  return 0;
}
// The IB scan's reader (s9gpuibscan=1, NativeAdreno-zzzz-ib-scan.patch), installed for good as the driver's DRAM reader: a word of the
// kernel's DRAM through the physical aperture after its line is cleaned and invalidated (the aperture holds no dirty line of a client
// BO since the zero-fill fix, so this drops a stale clean copy and nothing else), any other page through ml_phys_read_word
extern "C" vm_offset_t phystokv (uint64_t pa);
extern "C" uint64_t gPhysBase, gPhysSize;
// The driver's touched-page hook (s9-take-touched.patch). With s9touchaudit=N, one skipped page in every Nth answer is compared as DRAM and
// as the CPU caches hold it: DRAM, the cacheable aperture, DRAM again. Where DRAM kept its word and the caches have another, the line is
// cleaned and DRAM read once more: it takes the caches' word when the line was dirty (a store the GPU would miss), and keeps its own when the
// line was an old clean copy. Such a copy is "raced" when it equals what DRAM held as the check began: the check's own reads (or the prefetcher
// following them) brought it in and the GPU wrote the line before its turn. "stale" is one older than the check. The page's lines are dropped
// at the end
extern "C" uint64_t s9_pmap_take_touched (uint32_t page, unsigned count);
extern "C" uint64_t (*native_adreno_take_touched) (uint32_t page, unsigned count) __attribute__ ((weak_import));
extern "C" volatile uint64_t native_adreno_touched[4] __attribute__ ((weak_import));
extern "C" volatile uint64_t native_adreno_maint_phase[8][2] __attribute__ ((weak_import)), native_adreno_cache_stats[5] __attribute__ ((weak_import));
unsigned gTouchAudit;
volatile uint32_t gTouchAudited, gTouchDirty, gTouchStale, gTouchRaced, gTouchMoving;
uint64_t takeTouched (uint32_t page, unsigned count)
{
  const uint64_t touched = s9_pmap_take_touched (page, count);
  static uint32_t turn;
  if (!gTouchAudit || ++turn % gTouchAudit) return touched;
  const uint64_t all = count >= 64 ? ~0ull : (1ull << count) - 1;
  if (touched == all) return touched;
  unsigned pick = (turn / gTouchAudit) % count;
  while (touched >> pick & 1) pick = (pick + 1) % count;
  const uint64_t pa = (uint64_t) (page + pick) << 12;
  if (pa < gPhysBase || pa - gPhysBase >= gPhysSize) return touched;
  IOMemoryMap *map = nullptr;
  const uintptr_t dram = mapPhys (pa, 0x1000, &map);
  if (!dram) return touched;
  const uintptr_t cached = phystokv (pa);
  uint32_t dirty = 0, stale = 0, raced = 0, moving = 0, first[64];
  for (unsigned i = 0; i < 64; i++) first[i] = *reinterpret_cast<volatile uint32_t *> (dram + i * 64);
  __asm__ volatile ("dsb sy" ::: "memory");
  for (unsigned i = 0; i < 64; i++) {
    const unsigned at = (i * 29 & 63) * 64;
    const uint32_t before = *reinterpret_cast<volatile uint32_t *> (dram + at);
    __asm__ volatile ("dsb sy" ::: "memory");
    const uint32_t held = *reinterpret_cast<volatile uint32_t *> (cached + at);
    __asm__ volatile ("dsb sy" ::: "memory");
    const uint32_t after = *reinterpret_cast<volatile uint32_t *> (dram + at);
    if (before != after) moving++;
    else if (held != after) {
      __asm__ volatile ("dc civac, %0\n\tdsb sy" : : "r" (cached + at) : "memory");
      if (*reinterpret_cast<volatile uint32_t *> (dram + at) == held) dirty++;
      else if (held == first[at / 64]) raced++;
      else stale++;
    }
  }
  for (unsigned at = 0; at < 0x1000; at += 64) __asm__ volatile ("dc civac, %0" : : "r" (cached + at) : "memory");
  __asm__ volatile ("dsb sy" ::: "memory");
  OSSafeReleaseNULL (map);
  gTouchAudited = gTouchAudited + 1;
  if (dirty) gTouchDirty = gTouchDirty + 1;
  if (stale) gTouchStale = gTouchStale + 1;
  if (raced) gTouchRaced = gTouchRaced + 1;
  if (moving) gTouchMoving = gTouchMoving + 1;
  return touched;
}
int scanRead32 (uint64_t physical, uint32_t *value)
{
  if (physical & 3) return -1;
  if (physical >= gPhysBase && physical - gPhysBase < gPhysSize) {
    const uintptr_t va = phystokv (physical);
    __asm__ volatile ("dc civac, %0\n\tdsb sy" : : "r" (va & ~uintptr_t (63)) : "memory");
    *value = *reinterpret_cast<volatile uint32_t *> (va);
    return 0;
  }
  *value = ml_phys_read_word (static_cast<vm_offset_t> (physical));
  return 0;
}

// s9gpuperf=1 (default) : the compute hang's state. Performance counters of the SP, TP, UCHE and HLSQ (countables from Mesa's
// a6xx_perfcntrs.xml), programmed once the plugin runs, their deltas logged every 10 s: whether the hung kernel's waves still execute
// (instructions and fetches move) or are stuck (busy cycles move, nothing else). "s9gpu: perf <block> N s: name=delta ..."
// And the debug bus (msm's a6xx_get_debugbus: DBGC_CFG_DBGBUS_SEL_A..D = block << 8 | index, the 64-bit word in TRACE_BUF2/1) of the
// SP_0, TPL1_0, HLSQ and UCHE blocks, once idle and once hung, to diff: "s9gpu: dbgbus <when> <block> <index> <16 words>" (zero rows left out)
struct PerfGroup { const char *name; unsigned sel, ctr, count; const uint8_t *countables; const char *const *names; };
const uint8_t kSpSel[] = {0, 1, 4, 5, 8, 9, 20, 21, 24, 46, 47, 56, 64, 69, 78, 84};
const char *const kSpNames[] = {"busy", "alu", "stall_tp", "stall_uche", "wave_ctx", "wave_ctx_cyc", "wave_wait", "wave_fetch",
                                "long_sync", "uche_rd", "uche_wr", "cs_instr", "flow_ctl", "starve_hlsq", "eu_cs", "exec_waves"};
// s9gpusp=2 (2026-12-16, texture-layout analysis): the SP's other 16, to split Settings' SP time (alu ~29 % of busy, 2.6 M UCHE SP
// reads a frame only once Settings is up) between global-memory loads, instruction-cache misses and fragment instruction kinds.
const uint8_t kSpSel2[] = {0, 7, 14, 27, 30, 31, 37, 38, 39, 40, 41, 51, 52, 82, 83, 72};
const char *const kSpNames2[] = {"busy", "non_exec", "fs_dur", "lm_load", "gm_load", "gm_store", "fs_tex", "fs_cflow", "fs_efu",
                                 "fs_full_alu", "fs_half_alu", "icl1_req", "icl1_miss", "gm_lat_cyc", "gm_lat_n", "any_eu"};
static_assert(sizeof kSpSel2 == sizeof kSpSel, "the SP has 16 counters (s9gpusp=2)");
const uint8_t kTpSel[] = {0, 1, 3, 6, 7, 8, 9, 10, 48, 52, 55, 56};
const char *const kTpNames[] = {"busy", "stall_uche", "lat_trans", "l1_req", "l1_miss", "sp_tp", "tp_sp", "out_px", "frontend",
                                "backend", "starve_sp", "starve_uche"};
const uint8_t kUcheSel[] = {0, 1, 3, 4, 9, 13, 15, 18, 30, 31, 32, 33};
const char *const kUcheNames[] = {"busy", "stall_arb", "vbif_lat_n", "rd_beats_tp", "rd_req_tp", "rd_req_sp", "wr_req_sp", "evicts",
                                  "tph_ref_full", "tph_victim_full", "tph_ext_full", "vbif_stall_wr"};
const uint8_t kHlsqSel[] = {0, 1, 2, 5, 9, 10};
const char *const kHlsqNames[] = {"busy", "stall_uche", "stall_sp_state", "uche_lat_n", "cs_invocations", "cs_draws"};
// 2026-12-17 (half1: fp16 halved the full-precision ALU and changed nothing, at 270 or 710 MHz the frame's GPU wait stays ~50 ms):
// where the rest of the GPU's time goes. The CP's counters 1-7 (CP_0 stays ALWAYS_COUNT for the clock line): busy, busy with the
// graphics core idle, SQE idle, and the SQE's waits (sync, PM4 and system wait-for-idle, pipe out). The RBBM's four: the GPU busy
// (STATUS_MASKED under RBBM_PERFCTR_GPU_BUSY_MASKED, all ones), COM, VBIF and UCHE busy. a6xx_perfcntrs.xml.
const uint8_t kCpSel[] = {2, 1, 15, 23, 24, 25, 22};
const char *const kCpNames[] = {"busy", "busy_core_idle", "sqe_idle", "sync_stall", "pm4_wfi", "sys_wfi", "pipe_out_stall"};
const uint8_t kRbbmSel[] = {6, 7, 9, 12};
const char *const kRbbmNames[] = {"gpu_busy", "com_busy", "vbif_busy", "uche_busy"};
PerfGroup kPerf[] = {
  {"sp", 0xae10, 0x04a6, sizeof kSpSel, kSpSel, kSpNames},
  {"tp", 0xb610, 0x048e, sizeof kTpSel, kTpSel, kTpNames},
  {"uche", 0x0e1c, 0x0476, sizeof kUcheSel, kUcheSel, kUcheNames},
  {"hlsq", 0xbe10, 0x0444, sizeof kHlsqSel, kHlsqSel, kHlsqNames},
  {"cp", 0x08d1, 0x0402, sizeof kCpSel, kCpSel, kCpNames},
  {"rbbm", 0x0507, 0x041c, sizeof kRbbmSel, kRbbmSel, kRbbmNames},
};
constexpr unsigned kPerfGroups = sizeof kPerf / sizeof kPerf[0];
uint64_t gPerfLast[kPerfGroups][16];
// The driver's job times (NativeAdrenoSubmit.cpp noteJobTime): [0] jobs, [1] timed by the CP's stamps (gpu-timeline=1), [2..5] over
// 8/16/33/100 ms, [6] the longest (us), [7] rows written to the slow ring; a slow row: [0] fence | words/4 << 32 | ring << 40 |
// (priority + 1) << 44 | source << 52 | replays << 56, [1] us, [2] IB bytes, [3] pid | role << 32 | level << 40, [4] queue,
// [5] submit (us), [6] submit to retire (us), [7] job number.
extern "C" volatile uint32_t native_adreno_job_time[8] __attribute__ ((weak_import));
extern "C" volatile uint64_t native_adreno_submit_us[8] __attribute__ ((weak_import));   // NativeAdrenoSubmit.cpp: a submission's phases
extern "C" volatile uint64_t native_adreno_maint_kind[8][3] __attribute__ ((weak_import)), native_adreno_maint_walk[8] __attribute__ ((weak_import));
extern "C" volatile uint64_t native_adreno_slow_jobs[16][8] __attribute__ ((weak_import));
bool gPerfOn;
uint64_t gClkLast, gClkTime;   // CP_PERFCTR_CP_SEL_0 = ALWAYS_COUNT (0): GPU core cycles, against mach time
uint64_t perfRead (unsigned ctr, unsigned i)
{
  const unsigned r = ctr + 2 * i;
  uint32_t hi = rd (gRingGpu, (r + 1) << 2), lo = rd (gRingGpu, r << 2), hi2 = rd (gRingGpu, (r + 1) << 2);
  if (hi2 != hi) { lo = rd (gRingGpu, r << 2); hi = hi2; }
  return (uint64_t) hi << 32 | lo;
}
void perfProgram ()
{
  unsigned spSet = 1;
  if (PE_parse_boot_argn ("s9gpusp", &spSet, sizeof (spSet)) && spSet == 2) {
    kPerf[0].countables = kSpSel2;
    kPerf[0].names = kSpNames2;
    IOLog ("s9gpu: perf: SP counter set 2 (s9gpusp=2)\n");
  }
  wr (gRingGpu, 0x500 << 2, 1);   // RBBM_PERFCTR_CNTL
  for (unsigned g = 0; g < kPerfGroups; g++)
    for (unsigned i = 0; i < kPerf[g].count; i++) wr (gRingGpu, (kPerf[g].sel + i) << 2, kPerf[g].countables[i]);
  for (unsigned g = 0; g < kPerfGroups; g++)
    for (unsigned i = 0; i < kPerf[g].count; i++) gPerfLast[g][i] = perfRead (kPerf[g].ctr, i);
  wr (gRingGpu, 0x8d0 << 2, 0);                                        // CP_PERFCTR_CP_SEL_0: ALWAYS_COUNT
  gClkLast = perfRead (0x400, 0); gClkTime = mach_absolute_time ();
  gPerfOn = true;
}
void perfLog (unsigned s, bool flush = true)
{
  {
    const uint64_t c = perfRead (0x400, 0), now = mach_absolute_time ();
    uint64_t ns = 0;
    absolutetime_to_nanoseconds (now - gClkTime, &ns);
    IOLog ("s9gpu: perf clock %u s: %llu core cycles in %llu us (%llu kHz)\n", s, (unsigned long long) (c - gClkLast),
           (unsigned long long) (ns / 1000), (unsigned long long) (ns ? (c - gClkLast) * 1000000ull / ns : 0));
    gClkLast = c; gClkTime = now;
  }
  for (unsigned g = 0; g < kPerfGroups; g++) {
    char line[16 * 32] = {};
    for (unsigned i = 0; i < kPerf[g].count; i++) {
      const uint64_t v = perfRead (kPerf[g].ctr, i);
      snprintf (line + strlen (line), sizeof line - strlen (line), " %s=%llu", kPerf[g].names[i], (unsigned long long) (v - gPerfLast[g][i]));
      gPerfLast[g][i] = v;
    }
    IOLog ("s9gpu: perf %s %u s:%s\n", kPerf[g].name, s, line);
  }
  // "s9gpu: jobs N s: ..." the jobs retired since the last line and, one line each, the slow ring's new rows (at most 16)
  if (&native_adreno_job_time && &native_adreno_slow_jobs) {
    static uint32_t last[8];
    uint32_t now[8];
    for (unsigned i = 0; i < 8; i++) now[i] = native_adreno_job_time[i];
    IOLog ("s9gpu: jobs %u s: %u retired, %u CP-timed, over 8/16/33/100 ms %u/%u/%u/%u, longest since boot %u us\n", s, now[0] - last[0],
           now[1] - last[1], now[2] - last[2], now[3] - last[3], now[4] - last[4], now[5] - last[5], now[6]);
    if (&native_adreno_submit_us && &native_adreno_maint_kind && &native_adreno_maint_walk) {
      // where the submissions' time went since the last line, and the cache maintenance passes' work (passes and bytes per kind)
      static uint64_t subLast[8], kindLast[8][2], walkLast[8];
      uint64_t d[8], w[8];
      for (unsigned i = 0; i < 8; i++) { const uint64_t v = native_adreno_submit_us[i]; d[i] = v - subLast[i]; subLast[i] = v; }
      for (unsigned i = 0; i < 8; i++) { const uint64_t v = native_adreno_maint_walk[i]; w[i] = v - walkLast[i]; walkLast[i] = v; }
      char kinds[200] = {};
      for (unsigned k = 0; k < 8; k++) {
        const uint64_t n = native_adreno_maint_kind[k][0], b = native_adreno_maint_kind[k][1];
        if (n != kindLast[k][0])
          snprintf (kinds + strlen (kinds), sizeof kinds - strlen (kinds), " kind%u %llux %llu MB", k, (unsigned long long) (n - kindLast[k][0]),
                    (unsigned long long) ((b - kindLast[k][1]) >> 10));
        kindLast[k][0] = n; kindLast[k][1] = b;
      }
      if (d[0])
        IOLog ("s9gpu: submits %u s: %llu, %llu us each: check %llu, write-combine %llu, caches %llu, log %llu, ring %llu; walk %llu of %llu, reassert %llu;%s\n", s,
               d[0], d[6] / d[0], d[1] / d[0], d[2] / d[0], d[3] / d[0], d[4] / d[0], d[5] / d[0], w[1], w[2], w[6], kinds);
      if (d[0] && &native_adreno_touched && &native_adreno_maint_phase && &native_adreno_cache_stats) {
        static uint64_t touchLast[4], phaseLast[8], ticksLast;
        uint64_t t[4], p[8], us = 0;
        for (unsigned i = 0; i < 4; i++) { const uint64_t v = native_adreno_touched[i]; t[i] = v - touchLast[i]; touchLast[i] = v; }
        for (unsigned i = 0; i < 8; i++) { const uint64_t v = native_adreno_maint_phase[i][1]; p[i] = v - phaseLast[i]; phaseLast[i] = v; }
        const uint64_t ticks = native_adreno_cache_stats[0];
        absolutetime_to_nanoseconds (ticks - ticksLast, &us); ticksLast = ticks; us /= 1000;
        IOLog ("s9gpu: touched %u s: submits %llu of %llu pages, completions %llu of %llu; maintained by phase %llu/%llu/%llu/%llu/%llu/%llu/%llu/%llu "
               "KB, %llu us in all; audit %u pages, %u dirty, %u stale, %u raced, %u moving\n", s, t[1], t[0], t[3], t[2], p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7],
               us, gTouchAudited, gTouchDirty, gTouchStale, gTouchRaced, gTouchMoving);
      }
    }
    const uint32_t from = now[7] - last[7] > 16 ? now[7] - 16 : last[7];
    for (uint32_t m = from; m != now[7]; m++) {
      const volatile uint64_t *r = native_adreno_slow_jobs[m & 15];
      // src 1: the CP's stamps (time on the GPU); 2: the driver's clock from submit (or the ring's last retire) to retire
      IOLog ("s9gpu: slow job %u s: #%llu pid %u q %llu ring %llu src %llu: %llu us, submit to retire %llu us, ib %llu bytes, level %llu, "
             "at %llu us\n", s, (unsigned long long) r[7], (unsigned) r[3], (unsigned long long) r[4], (unsigned long long) (r[0] >> 40 & 15),
             (unsigned long long) (r[0] >> 52 & 15), (unsigned long long) r[1], (unsigned long long) r[6], (unsigned long long) r[2],
             (unsigned long long) (r[3] >> 40 & 0xffff), (unsigned long long) r[5]);
    }
    for (unsigned i = 0; i < 8; i++) last[i] = now[i];
  }
  if (flush) native_s9_ufs_log_flush ();
}
// The SoC's temperatures (TSENS v2, read only), with the GPU held at one DCVS level (s9gpulevel): TSENS0's TM at 0xc263000 and TSENS1's
// at 0xc265000 (the UEFI memory map), each sensor's status at TM + 0xa0 + 4n: LAST_TEMP bits 11:0 signed, in 0.1 C, VALID bit 21.
// Linux's sdm845 zones: TSENS0 1-4 and 7-10 the CPUs, 11/12 the GPU's top and bottom; TSENS1 2 the memory.
// "s9gpu: temp N s: gpu top/bottom T/T C, cpu max T C, mem T C"
void govLog (unsigned s);
void tempLog (unsigned s)
{
  static IOMemoryMap *m0, *m1;
  static uintptr_t tm0, tm1;
  if (!tm0) tm0 = mapPhys (0xc263000, 0x1000, &m0);
  if (!tm1) tm1 = mapPhys (0xc265000, 0x1000, &m1);
  if (!tm0 || !tm1) return;
  auto temp = [] (uintptr_t tm, unsigned n, int *t) {
    const uint32_t v = rd (tm, 0xa0 + 4 * n);
    *t = int32_t (v << 20) >> 20;   // sign-extend bits 11:0
    return (v & (1u << 21)) != 0;
  };
  int top = 0, bottom = 0, mem = 0, cpu = -2730, t;
  const bool vt = temp (tm0, 11, &top), vb = temp (tm0, 12, &bottom), vm = temp (tm1, 2, &mem);
  static const unsigned cpus[] = { 1, 2, 3, 4, 7, 8, 9, 10 };
  for (unsigned n : cpus) if (temp (tm0, n, &t) && t > cpu) cpu = t;
  auto c = [] (int d, char *out) { snprintf (out, 12, "%s%d.%d", d < 0 ? "-" : "", (d < 0 ? -d : d) / 10, (d < 0 ? -d : d) % 10); };
  char a[12], b[12], cc[12], mm[12];
  c (top, a); c (bottom, b); c (cpu, cc); c (mem, mm);
  IOLog ("s9gpu: temp %u s: gpu top/bottom %s%s/%s%s C, cpu max %s C, mem %s%s C\n", s, a, vt ? "" : "?", b, vb ? "" : "?", cc, mm,
         vm ? "" : "?");
}

void dbgbusDump (const char *when, bool flush = true)
{
  static const struct { const char *name; unsigned id; } blocks[] = {{"sp0", 0x40}, {"tpl1_0", 0x48}, {"hlsq", 0x04}, {"uche", 0x05}};
  wr (gRingGpu, 0x604 << 2, 0xfu << 28);   // DBGC_CFG_DBGBUS_CNTLT: SEGT 0xf
  wr (gRingGpu, 0x605 << 2, 0xfu << 24);   // CNTLM: ENABLE 0xf
  for (unsigned k = 0; k < 4; k++) { wr (gRingGpu, (0x608 + k) << 2, 0); wr (gRingGpu, (0x60c + k) << 2, 0); }   // IVTL, MASKL
  wr (gRingGpu, 0x610 << 2, 0x76543210); wr (gRingGpu, 0x611 << 2, 0xfedcba98);   // BYTEL_0/1
  unsigned rows = 0;
  for (const auto &b : blocks) {
    for (unsigned at = 0; at < 0x100; at += 8) {
      uint32_t w[16] = {};
      bool any = false;
      for (unsigned i = 0; i < 8; i++) {
        const uint32_t sel = (at + i) | b.id << 8;
        for (unsigned r = 0x600; r <= 0x603; r++) wr (gRingGpu, r << 2, sel);
        IODelay (1);
        w[2 * i] = rd (gRingGpu, 0x630 << 2); w[2 * i + 1] = rd (gRingGpu, 0x62f << 2);
        any |= w[2 * i] || w[2 * i + 1];
      }
      if (!any) continue;
      char line[16 * 9 + 1] = {};
      for (unsigned i = 0; i < 16; i++) snprintf (line + strlen (line), sizeof line - strlen (line), " %08x", w[i]);
      IOLog ("s9gpu: dbgbus %s %s %#x%s\n", when, b.name, at, line);
      rows++;
    }
    IOLog ("s9gpu: dbgbus %s %s: %u non-zero rows of 32\n", when, b.name, rows);
    rows = 0;
    if (flush) native_s9_ufs_log_flush ();
  }
}

// The GPU fault check (NativeAdreno-zzz-fault-check.patch): the table base of a job's address space, and the GPU ranges clients gave up
extern "C" { extern volatile uint32_t native_adreno_ib_scan_on, native_adreno_ib_scan[16][12], native_adreno_ib_scan_stats[5]; }
extern "C" uint64_t native_adreno_job_ttbr0 (uint32_t fence);
extern "C" { extern volatile uint32_t native_adreno_unmap_log[64][8], native_adreno_unmap_log_count; }
extern "C" uint64_t mach_absolute_time (void);
// msm's a6xx_fault_block: FSYNR1's low byte names the GPU client; the UCHE ones (1-3) are narrowed by UCHE_CLIENT_PF
const char *gpuFaultBlock (uint32_t fsynr1, uint32_t clientPf)
{
  static const char *const uche[8] = {"VFD", "SP", "VSC", "VPC", "HLSQ", "PC", "LRZ", "?"};
  switch (fsynr1 & 0xff) {
  case 0: return "CP";
  case 1: return "UCHE";
  case 2: return (clientPf & 7) ? "TP|VFD" : "TP";
  case 3: return uche[clientPf & 7];
  case 4: return "CCU";
  case 6: return "CDP prefetch";
  default: return "unknown";
  }
}
// After the first fault: which GPU block read FAR and under which table, whether FAR is mapped in the hung job's address space (the
// page check), and whether a client gave up a range over it lately (the unmap log)
void faultCheck (unsigned s, uint32_t fence)
{
  if (!gIrqOther[0]) return;
  const uint64_t far = (uint64_t) gIrqOther[4] << 32 | gIrqOther[5];
  const uint32_t pf = rd (gRingGpu, 0xe19 << 2);   // UCHE_CLIENT_PF
  const uint64_t bank = (uint64_t) gIrqOther[10] << 32 | gIrqOther[9], job = native_adreno_job_ttbr0 (fence);
  uint64_t pg[12] = {};
  const IOReturn ps = native_adreno_page_check (fence, far, pg, 12);
  IOLog ("s9gpu: metal %u s: fault check: FSR %#x FAR %#llx FSYNR0 %#x FSYNR1 %#x (%s, UCHE_CLIENT_PF %#x) CBFRSYNRA %#x\n",
         s, gIrqOther[3], (unsigned long long) far, gIrqOther[6], gIrqOther[7], gpuFaultBlock (gIrqOther[7], pf), pf, gIrqOther[8]);
  // a klog line holds about 256 bytes: the table and the page check go on a line of their own
  IOLog ("s9gpu: metal %u s: fault check: bank TTBR0 %#llx at the error, the job's VM %#llx (%s); FAR in the job's VM: status %#x, "
         "BO token %llu at %#llx, pid %lld, leaf %#llx = %#llx\n", s,
         (unsigned long long) bank, (unsigned long long) job, bank == job ? "the same" : "DIFFERENT", ps, (unsigned long long) pg[0],
         (unsigned long long) pg[1], (long long) pg[5], (unsigned long long) pg[8], (unsigned long long) pg[9]);
  const uint32_t count = native_adreno_unmap_log_count, now = uint32_t (mach_absolute_time () / 19200);
  unsigned shown = 0;
  for (uint32_t k = 0; k < 64 && k < count; k++) {
    volatile uint32_t *row = native_adreno_unmap_log[(count - 1 - k) & 63];
    const uint64_t base = (uint64_t) row[1] << 32 | row[0];
    if (far + (1u << 20) < base || far >= base + row[2] + (1u << 20)) continue;   // within 1 MiB of the range
    IOLog ("s9gpu: metal %u s: fault check: given up %u ms before: %#llx + %#x by pid %u (fences issued %u, retired %u)%s\n", s,
           now - row[4], (unsigned long long) base, row[2], row[3], row[5], row[6], far >= base && far < base + row[2] ? ", FAR inside" : "");
    if (++shown == 6) break;
  }
  IOLog ("s9gpu: metal %u s: fault check: %u of the last %u given-up ranges near FAR\n", s, shown, count < 64 ? count : 64);
  native_s9_ufs_log_flush ();
}

// The CP's own place (m4-ios27-g5k/g5l: the fixed budget below ran out before the IB the CP was in): its IB1 from the start to 64 words
// past where it fetched, the IB2 it is in (whole), the draw-state groups (CP_SET_DRAW_STATE) in force at the IB2's call, and the first
// descriptors of the bindless sets (SP_GFX_BINDLESS_BASE 0xab10, SP_CS_BINDLESS_BASE 0xa9e8) set before it. Buffers 30 (IB1), 31 (IB2)
// and 32.. (groups) in dumpIbs's format, for decode-ib-dump.py; then "s9gpu: cpdesc <gfx|cs> <set> <iova> (status)" and "s9gpu: cpdw"
// lines. Needs the dump's DRAM reader installed.
void dumpCpIbs (unsigned s, uint32_t fence, const uint64_t *jobIova, const uint32_t *jobDwords, uint32_t jobIbs)
{
  const uint64_t ib1 = (uint64_t) rd (gRingGpu, 0x929 << 2) << 32 | rd (gRingGpu, 0x928 << 2);
  const uint64_t ib2 = (uint64_t) rd (gRingGpu, 0x92c << 2) << 32 | rd (gRingGpu, 0x92b << 2);
  const uint32_t ib1Rem = rd (gRingGpu, 0x92a << 2), ib2Rem = rd (gRingGpu, 0x92d << 2);
  enum : uint32_t { kWords = 8192, kBufs = 16, kDescWords = 128 };
  uint32_t ib1Size = 0;
  for (uint32_t i = 0; i < jobIbs && i < 8; i++) if (jobIova[i] == ib1) ib1Size = jobDwords[i];
  IOLog ("s9gpu: metal %u s: cpdump: IB1 %#llx rem %#x (one of the job's: %u dwords), IB2 %#llx rem %#x\n", s, (unsigned long long) ib1,
         ib1Rem, ib1Size, (unsigned long long) ib2, ib2Rem);
  if (!ib1) return;
  uint32_t *w = static_cast<uint32_t *> (IOMalloc (kWords * 4));
  if (!w) return;
  uint64_t biova[kBufs] = {}, groups[32] = {};
  uint32_t bsize[kBufs] = {}, blimit[kBufs] = {}, gcount[32] = {}, nb = 0, used = 0;
  uint64_t gfx[5] = {}, cs[5] = {};
  // IB1: to 64 words past the fetch (the whole IB when its size is unknown is too much: 1024 words then)
  const uint32_t size1 = ib1Size ? ib1Size : 1024, pos1 = ib1Size && ib1Rem <= ib1Size ? ib1Size - ib1Rem : size1;
  biova[0] = ib1; bsize[0] = size1; blimit[0] = pos1 + 64 < size1 ? pos1 + 64 : size1; nb = 1;
  for (uint32_t b = 0; b < nb && used < kWords; b++) {
    const uint32_t want = blimit[b] < kWords - used ? blimit[b] : kWords - used;
    uint32_t *bw = w + used;
    IOReturn st = 0;
    for (uint32_t at = 0; at < want && !st; at += 64) st = peekRetry (fence, biova[b] + 4ull * at, bw + at, want - at < 64 ? want - at : 64);
    IOLog ("s9gpu: ibdump %u %#llx %u (read %u, status %#x)\n", 30 + b, (unsigned long long) biova[b], bsize[b], want, st);
    for (uint32_t at = 0; !st && at < want; at += 16) {
      char line[16 * 9 + 1] = {};
      for (uint32_t i = at; i < want && i < at + 16; i++) snprintf (line + strlen (line), sizeof line - strlen (line), " %08x", bw[i]);
      IOLog ("s9gpu: ibw %u %u%s\n", 30 + b, at, line);
      if ((at & 255) == 240) native_s9_ufs_log_flush ();
    }
    native_s9_ufs_log_flush ();
    used += want;
    if (st || b > 1) continue;   // the groups are not followed further
    // The state in force where the CP is: in the IB1 up to its last call of the IB2 the CP is in (or its fetch point when it is in no
    // IB2), in the IB2 up to its fetch point
    uint32_t stop = want;
    if (b == 0) {
      if (ib2) {
        for (uint32_t i = 0; i < want && i < pos1;) {
          const uint32_t h = bw[i];
          if ((h >> 28) == 7) {
            const uint32_t op = (h >> 16) & 0x7f, cnt = h & 0x3fff;
            if ((op == 0x3f || op == 0x37) && cnt >= 3 && i + 3 < want && ((uint64_t) bw[i + 2] << 32 | bw[i + 1]) == ib2) {
              stop = i + 4;
              if (nb == 1) { biova[1] = ib2; bsize[1] = bw[i + 3] & 0xfffff; blimit[1] = bsize[1]; nb = 2; }
            }
            i += 1 + cnt;
          } else if ((h >> 28) == 4) i += 1 + (h & 0x7f);
          else break;
        }
      } else stop = pos1 < want ? pos1 : want;
    } else if (bsize[1] >= ib2Rem) stop = bsize[1] - ib2Rem < want ? bsize[1] - ib2Rem : want;
    for (uint32_t i = 0; i < stop;) {
      const uint32_t h = bw[i];
      auto reg = [&] (uint32_t r, uint32_t v) {
        if (r >= 0xab10 && r < 0xab1a) gfx[(r - 0xab10) / 2] = (r & 1) ? (gfx[(r - 0xab10) / 2] & 0xffffffffull) | (uint64_t) v << 32
                                                                      : (gfx[(r - 0xab10) / 2] & ~0xffffffffull) | v;
        if (r >= 0xa9e8 && r < 0xa9f2) cs[(r - 0xa9e8) / 2] = (r & 1) ? (cs[(r - 0xa9e8) / 2] & 0xffffffffull) | (uint64_t) v << 32
                                                                     : (cs[(r - 0xa9e8) / 2] & ~0xffffffffull) | v;
      };
      if ((h >> 28) == 7) {
        const uint32_t op = (h >> 16) & 0x7f, cnt = h & 0x3fff;
        if (op == 0x43) {   // CP_SET_DRAW_STATE: COUNT 0-15, DISABLE 17, DISABLE_ALL_GROUPS 18, LOAD_IMMED 19, GROUP_ID 24-28
          for (uint32_t g = 0; g + 2 < cnt && i + 3 + g < want; g += 3) {
            const uint32_t d0 = bw[i + 1 + g], id = (d0 >> 24) & 0x1f;
            if (d0 & (1u << 18)) for (auto &c : gcount) c = 0;
            if (d0 & ((1u << 17) | (1u << 19))) { gcount[id] = 0; continue; }
            groups[id] = (uint64_t) bw[i + 3 + g] << 32 | bw[i + 2 + g]; gcount[id] = d0 & 0xffff;
          }
        } else if (op == 0x5c) for (uint32_t g = 0; g + 1 < cnt && i + 2 + g < want; g += 2) reg (bw[i + 1 + g], bw[i + 2 + g]);   // CP_CONTEXT_REG_BUNCH
        i += 1 + cnt;
      } else if ((h >> 28) == 4) {
        const uint32_t r0 = (h >> 8) & 0x7ffff, cnt = h & 0x7f;
        for (uint32_t k = 0; k < cnt && i + 1 + k < want; k++) reg (r0 + k, bw[i + 1 + k]);
        i += 1 + cnt;
      } else break;
    }
    if (b == nb - 1)   // after the last IB: the groups in force, each once
      for (uint32_t id = 0; id < 32 && nb < kBufs; id++) {
        if (!gcount[id] || !groups[id]) continue;
        bool seen = false;
        for (uint32_t k = 2; k < nb; k++) seen |= biova[k] == groups[id];
        if (!seen) { biova[nb] = groups[id]; bsize[nb] = blimit[nb] = gcount[id]; nb++; }
      }
  }
  // The groups set the bindless bases too: read them for the descriptor sets
  uint32_t off = 0;
  for (uint32_t b = 0; b < nb; b++) {
    const uint32_t n = blimit[b] < kWords - off ? blimit[b] : kWords - off;
    if (b >= 2) {
      const uint32_t *bw = w + off;
      for (uint32_t i = 0; i < n;) {
        const uint32_t h = bw[i];
        if ((h >> 28) == 4) {
          const uint32_t r0 = (h >> 8) & 0x7ffff, cnt = h & 0x7f;
          for (uint32_t k = 0; k < cnt && i + 1 + k < n; k++) {
            const uint32_t r = r0 + k, v = bw[i + 1 + k];
            if (r >= 0xab10 && r < 0xab1a) { uint64_t &x = gfx[(r - 0xab10) / 2]; x = (r & 1) ? (x & 0xffffffffull) | (uint64_t) v << 32 : (x & ~0xffffffffull) | v; }
            if (r >= 0xa9e8 && r < 0xa9f2) { uint64_t &x = cs[(r - 0xa9e8) / 2]; x = (r & 1) ? (x & 0xffffffffull) | (uint64_t) v << 32 : (x & ~0xffffffffull) | v; }
          }
          i += 1 + cnt;
        } else if ((h >> 28) == 7) i += 1 + (h & 0x3fff);
        else break;
      }
    }
    off += n;
  }
  for (unsigned kind = 0; kind < 2; kind++)
    for (unsigned set = 0; set < 5; set++) {
      const uint64_t base = (kind ? cs[set] : gfx[set]) & ~3ull;
      if (!base) continue;
      uint32_t d[kDescWords] = {};
      IOReturn st = 0;
      for (uint32_t at = 0; at < kDescWords && !st; at += 64) st = peekRetry (fence, base + 4ull * at, d + at, 64);
      IOLog ("s9gpu: cpdesc %s %u %#llx (status %#x)\n", kind ? "cs" : "gfx", set, (unsigned long long) base, st);
      for (uint32_t at = 0; !st && at < kDescWords; at += 16) {
        char line[16 * 9 + 1] = {};
        for (uint32_t i = at; i < at + 16; i++) snprintf (line + strlen (line), sizeof line - strlen (line), " %08x", d[i]);
        IOLog ("s9gpu: cpdw %s %u %u%s\n", kind ? "cs" : "gfx", set, at / 16, line);
      }
      native_s9_ufs_log_flush ();
    }
  IOLog ("s9gpu: metal %u s: cpdump end: %u buffers, %u words\n", s, nb, used);
  native_s9_ufs_log_flush ();
  IOFree (w, kWords * 4);
}

// Returns false when the driver's lock stayed taken (m4-gpu69: a fence wait held it for the whole second), so the caller tries again
extern "C" { extern volatile uint32_t native_gpu_restart[8]; }
bool dumpIbs (unsigned s)
{
  enum : uint32_t { kDumpWords = 3072, kMaxBufs = 24 };
  uint64_t iova[kMaxBufs] = {};
  uint32_t dwords[kMaxBufs] = {}, fence = 0, ibs = 0, n = 0;
  IOLog ("s9gpu: metal %u s: ibdump start\n", s);   // m4-gpu62 stopped before the job line: which step
  native_s9_ufs_log_flush ();
  IOReturn status = kIOReturnBusy;
  for (unsigned i = 0; i < 100 && status == kIOReturnBusy; i++)
    if ((status = native_adreno_job_ibs (0, &fence, &ibs, iova, dwords, 8, gDumpBusy >= 10)) == kIOReturnBusy) IOSleep (10);
  IOLog ("s9gpu: metal %u s: ibdump job: status %#x fence %u, %u IBs%s\n", s, status, fence, ibs, gDumpBusy >= 10 ? " (unlocked)" : "");
  for (uint32_t b = 0; !status && b < ibs && b < 8; b++)
    IOLog ("s9gpu: metal %u s: ibdump IB %u at %#llx, %u dwords\n", s, b, (unsigned long long) iova[b], dwords[b]);
  native_s9_ufs_log_flush ();
  if (status == kIOReturnBusy) { gDumpBusy++; return false; }
  if (status) { native_s9_ufs_log_flush (); return true; }
  n = ibs < 8 ? ibs : 8;
  uint32_t *words = static_cast<uint32_t *> (IOMalloc (kDumpWords * 4));
  if (!words) return true;
  int (*const savedRead) (uint64_t, uint32_t *) = native_adreno_dram_read32;
  if (!savedRead) native_adreno_dram_read32 = dumpRead32;
  static bool cpDumped;   // the first dump only: a later one is of whatever job is oldest then
  if (!cpDumped) { cpDumped = true; faultCheck (s, fence); dumpCpIbs (s, fence, iova, dwords, ibs); }
  uint32_t used = 0, csInstr = 0;
  uint64_t csObj = 0, csDesc = 0;
  for (uint32_t b = 0; b < n && used < kDumpWords; b++) {
    const uint32_t want = dwords[b] < kDumpWords - used ? dwords[b] : kDumpWords - used;
    uint32_t *w = words + used;
    status = 0;
    for (uint32_t at = 0; at < want && !status; at += 64) {
      if (at == 0 && b == 0) { IOLog ("s9gpu: metal %u s: ibdump peek\n", s); native_s9_ufs_log_flush (); }
      status = peekRetry (fence, iova[b] + 4ull * at, w + at, want - at < 64 ? want - at : 64);
    }
    IOLog ("s9gpu: ibdump %u %#llx %u%s (read %u, status %#x)\n", b, (unsigned long long) iova[b], dwords[b],
           b >= (ibs < 8 ? ibs : 8) ? " named" : "", want, status);
    if (status) continue;
    {
      uint32_t cw[64] = {};
      const uint32_t cn = want < 64 ? want : 64;
      native_adreno_dram_read32 = cachedRead32;
      const IOReturn cs = peekRetry (fence, iova[b], cw, cn);
      native_adreno_dram_read32 = dumpRead32;
      uint32_t differ = 0;
      for (uint32_t i = 0; i < cn; i++) differ += cw[i] != w[i];
      IOLog ("s9gpu: ibc %u: cached read status %#x, %u of %u words differ from DRAM\n", b, cs, differ, cn);
      uint64_t pg[12] = {};
      const IOReturn ps = b < (ibs < 8 ? ibs : 8) ? native_adreno_page_check (fence, iova[b], pg, 12) : kIOReturnUnsupported;
      IOLog ("s9gpu: ibpage %u: status %#x token %llu base %#llx; GPU leaf %#llx = %#llx; spans %#llx, view %#llx, client pid %lld va %#llx "
             "-> %#llx (word %#llx); flags %#llx, connections %llu\n", b, ps, (unsigned long long) pg[0], (unsigned long long) pg[1],
             (unsigned long long) pg[8], (unsigned long long) pg[9], (unsigned long long) pg[2], (unsigned long long) pg[3], (long long) pg[5],
             (unsigned long long) pg[4], (unsigned long long) pg[6], (unsigned long long) pg[11], (unsigned long long) pg[7],
             (unsigned long long) pg[10]);
      for (uint32_t at = 0; !cs && at < cn; at += 16) {
        char line[16 * 9 + 1] = {};
        for (uint32_t i = at; i < cn && i < at + 16; i++) snprintf (line + strlen (line), sizeof line - strlen (line), " %08x", cw[i]);
        IOLog ("s9gpu: ibc %u %u%s\n", b, at, line);
      }
    }
    for (uint32_t at = 0; at < want; at += 16) {
      char line[16 * 9 + 1] = {};
      for (uint32_t i = at; i < want && i < at + 16; i++) snprintf (line + strlen (line), sizeof line - strlen (line), " %08x", w[i]);
      IOLog ("s9gpu: ibw %u %u%s\n", b, at, line);
    }
    native_s9_ufs_log_flush ();
    // the buffers this one names, for a later pass (an IB1's are IB2s; their own nested ones are not followed further than the cap)
    for (uint32_t i = 0; i < want;) {
      const uint32_t h = w[i];
      if ((h >> 28) == 7) {
        const uint32_t op = (h >> 16) & 0x7f, cnt = h & 0x3fff;
        if ((op == 0x3f || op == 0x37 || op == 0x57) && cnt >= 3 && i + 3 < want && n < kMaxBufs) {
          iova[n] = (uint64_t) w[i + 2] << 32 | w[i + 1]; dwords[n] = w[i + 3] & 0xfffff; n++;
        } else if (op == 0x5c) {   // CP_CONTEXT_REG_BUNCH: register, value pairs (how Turnip's program state sets the CS shader)
          for (uint32_t g = 0; g + 1 < cnt && i + 2 + g < want; g += 2) {
            const uint32_t r = w[i + 1 + g], v = w[i + 2 + g];
            if (r == 0xa9b4) csObj = (csObj & ~0xffffffffull) | v;
            else if (r == 0xa9b5) csObj = (csObj & 0xffffffffull) | (uint64_t) v << 32;
            else if (r == 0xa9bc) csInstr = v;
          }
        } else if (op == 0x43) {
          for (uint32_t g = 0; g + 2 < cnt && i + 3 + g < want && n < kMaxBufs; g += 3) {
            const uint32_t d0 = w[i + 1 + g], c = d0 & 0xffff;
            if (!c || (d0 & ((1u << 17) | (1u << 18) | (1u << 19)))) continue;   // disabled or immediate: no buffer
            iova[n] = (uint64_t) w[i + 3 + g] << 32 | w[i + 2 + g]; dwords[n] = c; n++;
          }
        }
        i += 1 + cnt;
      } else if ((h >> 28) == 4) {
        // the compute shader's place and size (SP_CS_OBJ_START 0xa9b4/5, SP_CS_INSTR_SIZE 0xa9bc), for the shader dump below
        const uint32_t reg = (h >> 8) & 0x7ffff, cnt = h & 0x7f;
        for (uint32_t k = 0; k < cnt && i + 1 + k < want; k++) {
          const uint32_t r = reg + k, v = w[i + 1 + k];
          if (r == 0xa9b4) csObj = (csObj & ~0xffffffffull) | v;
          else if (r == 0xa9b5) csObj = (csObj & 0xffffffffull) | (uint64_t) v << 32;
          else if (r == 0xa9bc) csInstr = v;
          else if (r == 0xa9e8) csDesc = (csDesc & ~0xffffffffull) | (v & ~3u);
          else if (r == 0xa9e9) csDesc = (csDesc & 0xffffffffull) | (uint64_t) v << 32;
        }
        i += 1 + cnt;
      } else break;   // not a type 4 or 7 header: the Mac shows where
    }
    used += want;
  }
  // The hung job's last compute shader, for the Mac to disassemble (ir3-disasm): SP_CS_INSTR_SIZE counts 128-byte units.
  // "s9gpu: shdump <iova> <dwords>" then "s9gpu: shw <index> <words...>"
  if (csObj && csInstr) {
    const uint32_t total = csInstr * 32 < kDumpWords ? csInstr * 32 : kDumpWords;
    IOLog ("s9gpu: shdump %#llx %u (instr size %#x)\n", (unsigned long long) csObj, total, csInstr);
    IOReturn ss = 0;
    for (uint32_t at = 0; at < total && !ss; at += 64) ss = peekRetry (fence, csObj + 4ull * at, words + at, total - at < 64 ? total - at : 64);
    IOLog ("s9gpu: shdump read status %#x\n", ss);
    for (uint32_t at = 0; !ss && at < total; at += 16) {
      char line[16 * 9 + 1] = {};
      for (uint32_t i = at; i < total && i < at + 16; i++) snprintf (line + strlen (line), sizeof line - strlen (line), " %08x", words[i]);
      IOLog ("s9gpu: shw %u%s\n", at, line);
      if ((at & 255) == 240) native_s9_ufs_log_flush ();
    }
    native_s9_ufs_log_flush ();
  }
  // m4-gpu96: the shader is sound and the TP/UCHE are what stay busy, so the bindless descriptor set 0 it samples (SP_CS_BINDLESS_BASE[0]
  // 0xa9e8/9): its first 8 descriptors (16 words each) as the GPU reads them (DRAM) and through the cacheable map, to see a stale or
  // half-written descriptor. "s9gpu: dsdump <iova>", then "s9gpu: dsw <index> <words>" and "s9gpu: dsc <index> <words>" where they differ
  if (csDesc) {
    enum : uint32_t { kDesc = 128 };
    uint32_t *cw = words + kDumpWords - kDesc;
    IOReturn ds = 0, cs = 0;
    for (uint32_t at = 0; at < kDesc && !ds; at += 64) ds = peekRetry (fence, csDesc + 4ull * at, words + at, 64);
    native_adreno_dram_read32 = cachedRead32;
    for (uint32_t at = 0; at < kDesc && !cs; at += 64) cs = peekRetry (fence, csDesc + 4ull * at, cw + at, 64);
    native_adreno_dram_read32 = dumpRead32;
    uint32_t differ = 0;
    for (uint32_t i = 0; i < kDesc; i++) differ += words[i] != cw[i];
    IOLog ("s9gpu: dsdump %#llx: DRAM status %#x, cached status %#x, %u of %u words differ\n", (unsigned long long) csDesc, ds, cs, differ, kDesc);
    for (uint32_t at = 0; !ds && at < kDesc; at += 16) {
      char line[16 * 9 + 1] = {}, cline[16 * 9 + 1] = {};
      bool d = false;
      for (uint32_t i = at; i < at + 16; i++) {
        snprintf (line + strlen (line), sizeof line - strlen (line), " %08x", words[i]);
        snprintf (cline + strlen (cline), sizeof cline - strlen (cline), " %08x", cw[i]);
        d |= words[i] != cw[i];
      }
      IOLog ("s9gpu: dsw %u%s\n", at / 16, line);
      if (d && !cs) IOLog ("s9gpu: dsc %u%s\n", at / 16, cline);
    }
    native_s9_ufs_log_flush ();
  }
  IOFree (words, kDumpWords * 4);
  native_adreno_dram_read32 = savedRead;
  OSSafeReleaseNULL (gDumpMap);
  gDumpPage = ~0ull;
  IOLog ("s9gpu: metal %u s: ibdump end: %u buffers, %u words; wc audit %u/%u/%u/%u fail %#x reasserted %u, distrusted at %u; "
         "coherence %u: cached %#x DRAM %#x/%#x, mismatches %u (first %#x/%#x/%#x)\n", s, n, used, native_adreno_wc_audit[0],
         native_adreno_wc_audit[1], native_adreno_wc_audit[2], native_adreno_wc_audit[3], native_adreno_wc_audit[4],
         native_adreno_wc_audit[5], native_adreno_wc_distrusted, native_adreno_coherence[0], native_adreno_coherence[1],
         native_adreno_coherence[2], native_adreno_coherence[3], native_adreno_coherence[4], native_adreno_coherence[5],
         native_adreno_coherence[6], native_adreno_coherence[7]);
  native_s9_ufs_log_flush ();
  IOLog ("s9gpu: metal %u s: CP IB1 %#x%08x rem %#x, IB2 %#x%08x rem %#x\n", s, rd (gRingGpu, 0x929 << 2), rd (gRingGpu, 0x928 << 2),
         rd (gRingGpu, 0x92a << 2), rd (gRingGpu, 0x92c << 2), rd (gRingGpu, 0x92b << 2), rd (gRingGpu, 0x92d << 2));
  native_s9_ufs_log_flush ();
  return true;
}

// s9stuck=<ms> (default 200; 0 off): which thread holds a core. The hang bisect (m4-gpu64..74) left the hang with the Metal plugin
// loaded, and m4-gpu73's task_restartable_ranges_synchronize panic said a SpringBoard thread sat on a core in the kernel for over
// 655 ms, but its log has no PC for the other cores. ArmCpu calls this on every timer interrupt (patch-armcpu-sdm845.py's tick
// hook), in interrupt context: the interrupted state is the current thread's CPU data's cpu_int_state (thread + 0x1d0, then
// + 0xc0, as ml_at_interrupt_context reads it in this kernel; arm_saved_state64 with its 8-byte header: fp 0xf0, lr 0xf8, sp 0x100,
// pc 0x108, cpsr 0x110). A core interrupted in the kernel in the same thread as at its last tick, with no idle period between, has
// stayed there since that thread was first seen; past the threshold (then once per further threshold, 4 times a stay at most) its
// PC, LR and up to 8 frames of its frame-pointer chain (each frame above the last and within 16 KiB of the SP) go into a ring the
// stuck monitor logs and flushes at once. Symbolicate with atos -o kernel.macho
extern "C" void (*armcpu_tick_hook) (unsigned, bool);
extern "C" volatile uint32_t armcpu_core_timer[8];
extern "C" task_t get_threadtask (thread_t);
extern "C" void *get_bsdtask_info (task_t);   // proc_pid comes from vm_protos.h
extern "C" unsigned native_s9_therm_cpu_mhz (unsigned);   // Sdm845Thermal.cpp: the core's cluster step, 0 when unknown
struct StuckCore { uintptr_t thread, idle; uint64_t since, lastReport; uint32_t reports; };
struct StuckReport { uint32_t cpu, mhz; int32_t pid; uint64_t thread, stay, pc, lr, sp; uint32_t cpsr, frames; uint64_t bt[8]; uint32_t ticks[8]; };
StuckCore gStuckCore[8];
StuckReport gStuck[16];
volatile uint32_t gStuckSeq, gStuckHooked;
uint64_t gStuckThreshold;   // mach ticks
// m4-gpu75: every report was an idle thread (pid 0) interrupted in machine_idle or machine_track_platform_idle, which ArmCpu's
// from-idle flag does not cover; an interrupted PC in either is idle. Their extents in this kernel: 0x16c and 0x34 bytes
// therm2 (the CPU governor): 183 of 202 reports were the little cores' idle threads at 300 MHz, mostly at the interrupt enable
// in ml_set_interrupts_enabled_with_debug (PC 0x...41d478, called from processor_idle, frame 0 in idle_thread), where a tick
// that woke the core is taken once processor_idle unmasks interrupts. processor_idle and idle_thread count as idle too (extents
// 0x244 and 0x8c), and so does the interrupt enable when the first frame returns into one of them. The core's idle thread is
// also remembered at the first idle sample, and it never counts as stuck wherever its PC is
extern "C" char s9MachineIdle[] __asm__ ("_machine_idle");
extern "C" char s9TrackIdle[] __asm__ ("_machine_track_platform_idle");
extern "C" char s9ProcessorIdle[] __asm__ ("_processor_idle");
extern "C" char s9IdleThread[] __asm__ ("_idle_thread");
extern "C" char s9IntsEnabled[] __asm__ ("_ml_set_interrupts_enabled");
extern "C" char s9IntsEnabledDebug[] __asm__ ("_ml_set_interrupts_enabled_with_debug");
inline bool within (uint64_t pc, const char *f, uint64_t extent)
{
  const uint64_t a = reinterpret_cast<uintptr_t> (f);
  return pc >= a && pc < a + extent;
}
inline bool inIdleLoop (uint64_t pc) { return within (pc, s9ProcessorIdle, 0x244) || within (pc, s9IdleThread, 0x8c); }
inline bool inIdle (uint64_t pc, uint64_t lr, uint64_t fp, uint64_t sp)
{
  if (within (pc, s9MachineIdle, 0x180) || within (pc, s9TrackIdle, 0x40) || inIdleLoop (pc)) return true;
  if (!within (pc, s9IntsEnabledDebug, 0x78) && !within (pc, s9IntsEnabled, 0x4)) return false;
  if (inIdleLoop (lr)) return true;
  return fp && !(fp & 0xf) && fp >= sp && fp < sp + 0x4000 && (fp >> 60) == 0xf && inIdleLoop (reinterpret_cast<const uint64_t *> (fp)[1]);
}
void stuckTick (unsigned cpu, bool fromIdle)
{
  if (cpu > 7) return;
  StuckCore &c = gStuckCore[cpu];
  const uintptr_t t = reinterpret_cast<uintptr_t> (current_thread ());
  const uintptr_t cd = t ? *reinterpret_cast<const uintptr_t *> (t + 0x1d0) : 0;
  const uintptr_t st = cd ? *reinterpret_cast<const uintptr_t *> (cd + 0xc0) : 0;
  const uint64_t now = mach_absolute_time ();
  if (!st) { c.thread = 0; return; }
  const uint32_t cpsr = *reinterpret_cast<const uint32_t *> (st + 0x110);
  const bool kernel = (cpsr & 0xc) != 0;   // M[3:2]: the exception level it was interrupted at
  bool idle = fromIdle || (c.idle && t == c.idle);
  if (!idle && kernel) {
    idle = inIdle (*reinterpret_cast<const uint64_t *> (st + 0x108), *reinterpret_cast<const uint64_t *> (st + 0xf8),
                   *reinterpret_cast<const uint64_t *> (st + 0xf0), *reinterpret_cast<const uint64_t *> (st + 0x100));
    if (idle && !c.idle) c.idle = t;
  }
  if (idle || !kernel || c.thread != t) { c.thread = t; c.since = now; c.lastReport = 0; c.reports = 0; return; }
  const uint64_t stay = now - c.since;
  if (stay < gStuckThreshold || c.reports >= 4 || (c.reports && stay < c.lastReport + gStuckThreshold)) return;
  c.reports++; c.lastReport = stay;
  const uint32_t n = gStuckSeq;
  StuckReport &r = gStuck[n & 15];
  r.cpu = cpu; r.thread = t; r.stay = stay; r.mhz = native_s9_therm_cpu_mhz (cpu);
  r.pc = *reinterpret_cast<const uint64_t *> (st + 0x108);
  r.lr = *reinterpret_cast<const uint64_t *> (st + 0xf8);
  r.sp = *reinterpret_cast<const uint64_t *> (st + 0x100);
  r.cpsr = cpsr;
  uint64_t fp = *reinterpret_cast<const uint64_t *> (st + 0xf0);
  uint32_t f = 0;
  for (uint64_t last = r.sp; f < 8 && fp && !(fp & 0xf) && fp >= last && fp < r.sp + 0x4000 && (fp >> 60) == 0xf; f++) {
    r.bt[f] = reinterpret_cast<const uint64_t *> (fp)[1];
    last = fp + 16;
    fp = reinterpret_cast<const uint64_t *> (fp)[0];
  }
  r.frames = f;
  task_t task = get_threadtask (reinterpret_cast<thread_t> (t));
  void *proc = task ? get_bsdtask_info (task) : nullptr;
  r.pid = proc ? proc_pid (static_cast<struct proc *> (proc)) : -1;
  for (unsigned i = 0; i < 8; i++) r.ticks[i] = armcpu_core_timer[i];
  __asm__ volatile ("dmb ish" ::: "memory");
  gStuckSeq = n + 1;
}
void stuckMonitor (void *, wait_result_t)
{
  uint32_t seen = 0;
  for (;;) {
    IOSleep (50);
    const uint32_t seq = gStuckSeq;
    if (seq == seen) continue;
    if (seq - seen > 16) seen = seq - 16;
    for (; seen != seq; seen++) {
      const StuckReport r = const_cast<const StuckReport &> (gStuck[seen & 15]);
      uint64_t ns = 0;
      absolutetime_to_nanoseconds (r.stay, &ns);
      char bt[8 * 19 + 1] = {};
      for (uint32_t i = 0; i < r.frames && i < 8; i++) snprintf (bt + strlen (bt), sizeof bt - strlen (bt), " %llx", (unsigned long long) r.bt[i]);
      IOLog ("s9stuck: #%u cpu %u pid %d thread %#llx in the kernel for %llu ms at %u MHz: pc %llx lr %llx sp %llx cpsr %#x; frames%s; "
             "ticks %u/%u/%u/%u/%u/%u/%u/%u\n", seen, r.cpu, r.pid, (unsigned long long) r.thread, (unsigned long long) (ns / 1000000), r.mhz,
             (unsigned long long) r.pc, (unsigned long long) r.lr, (unsigned long long) r.sp, r.cpsr, bt, r.ticks[0], r.ticks[1],
             r.ticks[2], r.ticks[3], r.ticks[4], r.ticks[5], r.ticks[6], r.ticks[7]);
    }
    static uint64_t lastFlush;
    const uint64_t now = mach_absolute_time ();
    uint64_t gap = 0;
    absolutetime_to_nanoseconds (now - lastFlush, &gap);
    if (gap >= 1000000000ull) { lastFlush = now; native_s9_ufs_log_flush (); }
  }
}
void startStuckSampler ()
{
  unsigned ms = 200;
  PE_parse_boot_argn ("s9stuck", &ms, sizeof (ms));
  if (!ms || gStuckHooked) return;
  nanoseconds_to_absolutetime (uint64_t (ms) * 1000000ull, &gStuckThreshold);
  thread_t th = nullptr;
  if (kernel_thread_start (stuckMonitor, nullptr, &th) == KERN_SUCCESS) {
    thread_deallocate (th);
    gStuckHooked = 1;
    armcpu_tick_hook = stuckTick;
  }
  IOLog ("s9stuck: sampler %s, threshold %u ms\n", gStuckHooked ? "on" : "off (no thread)", ms);
}

void metalMonitor (void *, wait_result_t)
{
  startStuckSampler ();
  bool dumped = false;
  unsigned dumpTries = 0;
  int metalStatus = 0;
  const unsigned metalStage = publishMetal (&metalStatus);
  IOLog ("s9gpu: G3c: AGXAccelerator for Metal: stage %u of 5, status %#x\n", metalStage, metalStatus);
  native_s9_ufs_log_flush ();
  int lastAddon = -2;
  const volatile NativeAdrenoMetalDiag &d = native_adreno_metal_diag;
  uint32_t lastMarks = ~0u, lastOpens = ~0u, lastReads = ~0u;
  char lastReport[64] = {}, lastReport2[64] = {};
  unsigned fast = 0;   // half-second steps for 20 s after the plugin's markers move
  for (unsigned s = 0, ms = 0; s < 900; ms += fast ? 500 : 2000, s = ms / 1000) {
    const int addon = native_gpu_addon_stage * 100 + native_gpu_addon_files;
    if (addon != lastAddon) {
      lastAddon = addon;
      IOLog ("s9gpu: metal %u s: addon files %d (written %d, same %d, failed %d, error %d); Extensions mount stage %d status %d, "
             "LaunchDaemons stage %d status %d\n", s, native_gpu_addon_files, native_gpu_addon_written, native_gpu_addon_same,
             native_gpu_addon_failed, native_gpu_addon_error, native_gpu_addon_stage, native_gpu_addon_status, native_gpu_addon2_stage,
             native_gpu_addon2_status);
    }
    char report[64], report2[64];
    memcpy (report, const_cast<const char *> (d.report), 64); report[63] = 0;
    memcpy (report2, const_cast<const char *> (d.report2), 64); report2[63] = 0;
    if (d.marks_total != lastMarks) fast = 40;
    if (d.marks_total != lastMarks || d.opens != lastOpens || d.property_reads != lastReads || strcmp (report, lastReport) ||
        strcmp (report2, lastReport2)) {
      lastMarks = d.marks_total; lastOpens = d.opens; lastReads = d.property_reads;
      memcpy (lastReport, report, 64); memcpy (lastReport2, report2, 64);
      char marks[16 * 5 + 1] = {};
      const uint32_t n = d.marks_total < 16 ? d.marks_total : 16;
      for (uint32_t i = 0; i < n; i++) {   // oldest first of the last 16
        const uint32_t v = d.marks[(d.marks_total - n + i) & 15];
        snprintf (marks + strlen (marks), sizeof marks - strlen (marks), "%x ", v & 0xffff);
      }
      IOLog ("s9gpu: metal %u s: opens %u busy %u bad %u closes %u, property reads %u (name %u, by %s), grants %u, sandbox macf %u res "
             "%#x; starter %s, opener %s\n", s, d.opens, d.busy, d.bad, d.closes, d.property_reads, d.name_reads,
             const_cast<const char *> (d.reader[0]), d.grants, d.chk_macf, d.chk_res, const_cast<const char *> (d.starter[0]),
             const_cast<const char *> (d.opener[0]));
      if (&native_adreno_mount_fail && native_adreno_mount_fail[3])
        IOLog ("s9gpu: metal %u s: mount failures %u, the last: step %u, status %#x, detail %#x\n", s, native_adreno_mount_fail[3],
               native_adreno_mount_fail[0], native_adreno_mount_fail[1], native_adreno_mount_fail[2]);
      if (&native_adreno_vm_lost && native_adreno_vm_lost[0])
        IOLog ("s9gpu: metal %u s: process tables lost %u (last kit status %u), their jobs dropped %u, connections abandoned %u\n", s,
               native_adreno_vm_lost[0], native_adreno_vm_lost[3], native_adreno_vm_lost[1], native_adreno_vm_lost[2]);
      // These two only when their counts change: m4-ios27-early1 printed them with every status line (~100 pairs after two faults)
      static uint32_t earlySeen, deferredSeen;
      if (&native_adreno_recovery_early && native_adreno_recovery_early[0] + native_adreno_recovery_early[1] != earlySeen &&
          (earlySeen = native_adreno_recovery_early[0] + native_adreno_recovery_early[1]))
        IOLog ("s9gpu: metal %u s: faults seen latched: recoveries started at once %u, ended with nothing outstanding %u (last FSR %#x FAR lo "
               "%#x, %u ms after the full check)\n", s, native_adreno_recovery_early[0], native_adreno_recovery_early[1],
               native_adreno_recovery_early[2], native_adreno_recovery_early[3], native_adreno_recovery_early[4]);
      if (&native_adreno_vm_deferred && native_adreno_vm_deferred[0] + native_adreno_vm_deferred[1] != deferredSeen &&
          (deferredSeen = native_adreno_vm_deferred[0] + native_adreno_vm_deferred[1]))
        IOLog ("s9gpu: metal %u s: table audits put off for a latched fault %u, given up past the limit %u (last FSR %#x)\n", s,
               native_adreno_vm_deferred[0], native_adreno_vm_deferred[1], native_adreno_vm_deferred[2]);
      IOLog ("s9gpu: metal %u s: marks %u: %s\n", s, d.marks_total, marks);
      IOLog ("s9gpu: metal %u s: report \"%s\"; turnip \"%s\"\n", s, report, report2);
      native_s9_ufs_log_flush ();
    }
    {
      static int perfWanted = -1;
      static unsigned lastPerf, perfStart, idleBus;
      if (perfWanted < 0) { unsigned v = 1; PE_parse_boot_argn ("s9gpuperf", &v, sizeof v); perfWanted = v != 0; }
      if (perfWanted && d.marks_total) {
        if (!gPerfOn) { perfProgram (); lastPerf = perfStart = s; }
        else if (s >= lastPerf + 10) { lastPerf = s; tempLog (s); govLog (s); perfLog (s); }
        // the idle baseline of the debug bus: the first tick 20 s after the counters started with RBBM idle (status 0x1) and no hang yet
        if (!idleBus && s >= perfStart + 20 && rd (gRingGpu, 0x210 << 2) == 1 && !gCpErr[0] && native_adreno_recovery[0] == 0) { idleBus = 1; dbgbusDump ("idle"); }
      }
    }
    static unsigned lastStats = ~0u;
    // every 10 s by its own clock: the monitor's ticks drift off whole tens after a minute or so (m4-gpu98..105 lost these lines)
    if (d.marks_total && (lastStats == ~0u || s >= lastStats + 10 || (fast && !gCpErr[0])) && s != lastStats) {
      lastStats = s;   // once the plugin runs: the CP, the interrupt and the driver's waits, every 10 s
      const uintptr_t cb = reinterpret_cast<uintptr_t> (gSmmuBase) + 0x9000;
      IOLog ("s9gpu: metal %u s: inflight method %u; CP rptr %#x wptr %#x, RBBM status %#x int0 %#x, CP hw fault %#x int %#x; "
             "cb1 fsr %#x far %#x%08x fsynr0 %#x\n", s, d.inflight, rd (gRingGpu, 0x806 << 2), rd (gRingGpu, 0x807 << 2),
             rd (gRingGpu, 0x210 << 2), rd (gRingGpu, 0x201 << 2), rd (gRingGpu, 0x821 << 2), rd (gRingGpu, 0x823 << 2), rd (cb, 0x58),
             rd (cb, 0x64), rd (cb, 0x60), rd (cb, 0x68));
      IOLog ("s9gpu: metal %u s: %u GPU interrupts (seen %#x); fence wake %llu/%llu/%llu/%llu/%llu/%llu/%llu; waits %llu, %llu us, "
             "longest %llu us; recovery hangs %u restarts %u faults %u\n", s, gIrqCount, gIrqSeen,
             (unsigned long long) native_adreno_fence_wake[0], (unsigned long long) native_adreno_fence_wake[1],
             (unsigned long long) native_adreno_fence_wake[2], (unsigned long long) native_adreno_fence_wake[3],
             (unsigned long long) native_adreno_fence_wake[4], (unsigned long long) native_adreno_fence_wake[5],
             (unsigned long long) native_adreno_fence_wake[6], (unsigned long long) native_adreno_wait_outer[0],
             (unsigned long long) native_adreno_wait_outer[1], (unsigned long long) native_adreno_wait_outer[3],
             native_adreno_recovery[0], native_adreno_recovery[1], native_adreno_recovery_fault[0]);
      // gpuRestart's own counts, when they changed: restarts, a failed one's step and status, RBBM_STATUS after the reset and after
      // the CP init, the VBIF ack, the fence it restarted at; and the driver's failed restarts, last hung fence, replays and guilty hangs
      static uint32_t lastRestarts = ~0u;
      if (native_gpu_restart[0] != lastRestarts) {
        lastRestarts = native_gpu_restart[0];
        IOLog ("s9gpu: metal %u s: restart %u: failed step %u status %#x, RBBM status %#x after the reset, %#x after the CP init, VBIF "
               "ack %#x, at fence %u; driver: failed %u, hung fence %u, replayed %u, guilty %u\n", s, native_gpu_restart[0],
               native_gpu_restart[1], native_gpu_restart[2], native_gpu_restart[3], native_gpu_restart[5], native_gpu_restart[4],
               native_gpu_restart[6], native_adreno_recovery[2], native_adreno_recovery[3], native_adreno_recovery[5],
               native_adreno_recovery[6]);
        if (&native_adreno_recovery_late_fault && native_adreno_recovery_late_fault[0])
          IOLog ("s9gpu: metal %u s: faults latched again before the reset and ended after it: %u (FSR %#x FAR 0x%x%08x FSYNR0 %#x)\n", s,
                 native_adreno_recovery_late_fault[0], native_adreno_recovery_late_fault[1], native_adreno_recovery_late_fault[3],
                 native_adreno_recovery_late_fault[2], native_adreno_recovery_late_fault[4]);
        // Where the driver's recover() stopped when it failed (NativeAdrenoSubmit.cpp): step 1 fence read, 2 the restart hook, 3 the table
        // write, 4 the NOP, 5 a replayed job's VM, 6 its submission; then the status or value there, the fence, the last submitted
        if (native_adreno_recovery[2])
          IOLog ("s9gpu: metal %u s: driver recovery stopped at step %u (%#x), fence %u of %u; SMMU faults ended before restarts %u (FSR %#x "
                 "FAR 0x%x%08x FSYNR0 %#x)\n", s, native_adreno_recover_trace[0], native_adreno_recover_trace[1], native_adreno_recover_trace[2],
                 native_adreno_recover_trace[3], native_adreno_recovery_fault[0], native_adreno_recovery_fault[1], native_adreno_recovery_fault[3],
                 native_adreno_recovery_fault[2], native_adreno_recovery_fault[4]);
      }
      IOLog ("s9gpu: metal %u s: display: swaps %u flips %u retired %u; held for the GPU %u (longest %u us, %u past 250 ms); GPU "
             "stopped %u\n", s, native_legacy_swapstat[0], native_legacy_swapstat[9], native_legacy_swapstat[11], native_legacy_direct[9],
             native_legacy_direct[11], native_legacy_direct[12], native_adreno_gpu_stopped);
      IOLog ("s9gpu: metal %u s: stall handler: kicks %u (fence %u), bus drains %u (fence %u), VBIF ack %#x after %u reads\n", s,
             native_adreno_unstick[0], native_adreno_unstick[1], native_adreno_unstick[4], native_adreno_unstick[7],
             native_adreno_unstick[5], native_adreno_unstick[6]);
      if (gIrqOther[0])
        IOLog ("s9gpu: metal %u s: first error interrupt %#x: RBBM status %#x, CP int %#x, cb1 fsr %#x far %#x%08x; masked as storms %#x\n",
               s, gIrqOther[0], gIrqOther[1], gIrqOther[2], gIrqOther[3], gIrqOther[4], gIrqOther[5], gIrqStorm);
      if (gCpErr[0])
        IOLog ("s9gpu: metal %u s: CP error (status %#x): CP_INTERRUPT_STATUS %#x, possible opcode %#x (s9gpusqestat), rptr %#x, hw fault %#x\n",
               s, gCpErr[0], gCpErr[1], gCpErr[2], gCpErr[6], gCpErr[7]);
      native_s9_ufs_log_flush ();
    }
    // The UFS copy keeps only the newest 64 KiB, so after the first dump it is taken again each 60 s (5 times) to land near the end
    static unsigned lastDump, redumps;
    // s9tutrace=1: Turnip's command-stream rows as they come (m4-gpu84). With the render server on Metal (G4, m4-gpu89) they arrive with
    // every frame and push everything else out of the 64 KiB ring, so they are opt-in.
    static int tuTrace = -1;
    if (tuTrace < 0) { unsigned v = 0; PE_parse_boot_argn ("s9tutrace", &v, sizeof v); tuTrace = v == 1; }
    if (tuTrace && native_adreno_tu_trace_count) { static uint32_t lastTrace; if (native_adreno_tu_trace_count != lastTrace) { lastTrace = native_adreno_tu_trace_count; logTuTrace (s); native_s9_ufs_log_flush (); } }
    // m4-gpu95: the hang at fence 508 raised no CP error (int0 0, the stall handler's bus drain ran instead), only the hangcheck's
    // count: that starts the dump too, when no restart clears it (s9gpurecover=0)
    const bool hungUnrecovered = !native_gpu_restart[0] && native_adreno_recovery[0] >= 4;
    // m4-ios27-g5k/g5l: an SMMU fault in the GPU's bank raises no GPU interrupt of its own. The first one this monitor sees starts the
    // dump too (before the hang check's restart clears it), with the fault registers kept as the interrupt keeps them (status
    // 0x80000000: found here)
    static bool faultSeen;
    if (!faultSeen) {
      const uintptr_t cb = reinterpret_cast<uintptr_t> (gSmmuBase) + 0x9000;
      if (rd (cb, 0x58) & ~0x600u) {
        faultSeen = true;
        if (!gIrqOther[0]) {
          gIrqOther[1] = rd (gRingGpu, 0x210 << 2); gIrqOther[2] = rd (gRingGpu, 0x823 << 2);
          gIrqOther[3] = rd (cb, 0x58); gIrqOther[4] = rd (cb, 0x64); gIrqOther[5] = rd (cb, 0x60);
          gIrqOther[6] = rd (cb, 0x68); gIrqOther[7] = rd (cb, 0x6c);
          gIrqOther[8] = rd (reinterpret_cast<uintptr_t> (gSmmuBase), 0x1404);
          gIrqOther[9] = rd (cb, 0x20); gIrqOther[10] = rd (cb, 0x24);
          gIrqOther[0] = 0x80000000u;
        }
        IOLog ("s9gpu: metal %u s: SMMU fault seen by the monitor: FSR %#x FAR 0x%x%08x\n", s, gIrqOther[3], gIrqOther[4], gIrqOther[5]);
      }
    }
    // The IB scan (s9gpuibscan=1): each new hit, and the totals every 30 s
    if (native_adreno_ib_scan_on) {
      static uint32_t shownHits;
      const uint32_t hits = native_adreno_ib_scan_stats[2];
      if (hits - shownHits > 16) shownHits = hits - 16;
      for (; shownHits != hits; shownHits++) {
        const volatile uint32_t *r = native_adreno_ib_scan[shownHits & 15];
        IOLog ("s9gpu: metal %u s: ib scan hit %u: pid %u fence %u IB %u op %#x group %u dword %u of IB %#x%08x: word %#x, address "
               "%#x %#x (DRAM %#x %#x), handle at 1:%08x %#x\n", s, shownHits + 1, r[0], r[1], r[2] & 0xff, (r[2] >> 8) & 0xff,
               r[2] >> 16, r[3], r[5], r[4], r[6], r[7], r[8], r[9], r[10], r[7], r[11]);
      }
      // Turnip's BO reports (turnip-darwin-bo-check.patch: note kind 9, tags 0x300..0x315 in the low half of the first word), each as
      // two lines of 15 words (a klog line holds about 256 bytes)
      static uint32_t seenTu;
      const uint32_t tuCount = native_adreno_tu_trace_count;
      if (tuCount - seenTu > 64) seenTu = tuCount - 64;
      for (; seenTu != tuCount; seenTu++) {
        const volatile uint32_t *r = native_adreno_tu_trace[seenTu & 63];
        if ((r[1] & 0xffff) < 0x300) continue;
        char a[15 * 9 + 1] = {}, b[15 * 9 + 1] = {};
        for (unsigned k = 0; k < 15; k++) {
          snprintf (a + strlen (a), sizeof a - strlen (a), " %08x", r[1 + k]);
          snprintf (b + strlen (b), sizeof b - strlen (b), " %08x", r[16 + k]);
        }
        IOLog ("s9gpu: metal %u s: tu bo pid %u:%s\n", s, r[0], a);
        IOLog ("s9gpu: metal %u s: tu bo pid %u +%s\n", s, r[0], b);
      }
      static unsigned lastStats;
      if (s >= lastStats + 30) {
        lastStats = s;
        IOLog ("s9gpu: metal %u s: ib scan: %u submissions, %u dwords, %u hits, %u unreadable IBs, %u us\n", s, native_adreno_ib_scan_stats[0],
               native_adreno_ib_scan_stats[1], native_adreno_ib_scan_stats[2], native_adreno_ib_scan_stats[3], native_adreno_ib_scan_stats[4]);
      }
    }
    if ((gCpErr[0] || hungUnrecovered || faultSeen) && !dumped && dumpTries < 60) { dumpTries++; dumped = dumpIbs (s); lastDump = s; if (dumped) { if (gPerfOn) perfLog (s); dbgbusDump ("hung"); } }
    else if (dumped && gCpErr[0] && redumps < 5 && s >= lastDump + 60) { redumps++; lastDump = s; (void) dumpIbs (s); if (tuTrace) logTuTrace (s, true); native_s9_ufs_log_flush (); }
    // The hang bisect (m4-gpu64/65): it needs both Metal and the interrupt, and m4-gpu63 hung before the plugin ran. The interrupt's
    // counts whenever they move, whatever the markers, so a storm or a stuck line shows before the watchdog bites
    {
      static uint32_t lastCount = ~0u, lastEmpty = ~0u;
      if (gIrqCount != lastCount || gIrqEmpty != lastEmpty) {
        lastCount = gIrqCount; lastEmpty = gIrqEmpty;
        IOLog ("s9gpu: metal %u s: irq count %u seen %#x empty run %u storm %#x other %#x\n", s, gIrqCount, gIrqSeen, gIrqEmpty,
               gIrqStorm, gIrqOther[0]);
        native_s9_ufs_log_flush ();
      }
      // m4-gpu64..68: the hang needs the plugin bundle loaded (no hang with Metal off, or without the addon), and comes before any
      // marker; so the plugin's kernel calls, whenever they move
      static uint32_t lastCalls = ~0u, lastInflight = ~0u, lastMaps = ~0u, lastExt = ~0u;
      static unsigned lastCallLog = ~0u;   // m4-gpu79: a line per call filled the 64 KiB ring; at most one each 10 s
      if ((d.calls != lastCalls || d.inflight != lastInflight || d.mb_maps != lastMaps || d.ext_entries != lastExt) &&
          (lastCallLog == ~0u || s >= lastCallLog + 10)) {
        lastCallLog = s;
        lastCalls = d.calls; lastInflight = d.inflight; lastMaps = d.mb_maps; lastExt = d.ext_entries;
        IOLog ("s9gpu: metal %u s: calls %u last selector %u status %#x, inflight %u (since %u calls), ext %u sel %u status %#x, "
               "mailbox maps %u calls %u, opens %u closes %u, forced unmaps %u; opener %s/%s/%s\n", s, d.calls, d.last_selector,
               d.last_status, d.inflight, d.inflight_since_calls, d.ext_entries, d.ext_selector, d.ext_status, d.mb_maps, d.mb_calls,
               d.opens, d.closes, d.forced_unmaps, const_cast<const char *> (d.opener[0]), const_cast<const char *> (d.opener[1]),
               const_cast<const char *> (d.opener[2]));
        native_s9_ufs_log_flush ();
      }
    }
    if (fast) fast--;
    IOSleep (fast ? 500 : 2000);
  }
}

extern "C" void native_adreno_set_restart (NativeAdrenoRestart, void *) __attribute__((weak));
// s9gpugov=1 (default): devfreq's simple_ondemand, as msm runs the A630: every s9gpugovms (50) ms the GPU's busy share from the GMU's
// power counter (GMU_CX_GMU_POWER_COUNTER_XOCLK_0, dwords 0x5044/5, busy time at 19.2 MHz: a630HwInit selects it, as a6xx_gpu_busy reads
// it). At 90 % busy or more the top level; under it the lowest level at or above the current clock x busy / 85 %. The bus level follows
// the GPU level (kBwFor), so DDR is voted down when the GPU idles. s9gpuminlevel / s9gpumaxlevel (1 / 7) bound it.
// "s9gpu: gov N s: ..." every 10 s with the time spent at each level
volatile uint32_t gGovMs[8], gGovChanges, gGovUtil, gGovFails;
uint64_t gpuBusyTicks ()
{
  uint32_t hi = rd (gGmuCp, 0x5045 << 2), lo = rd (gGmuCp, 0x5044 << 2);
  const uint32_t hi2 = rd (gGmuCp, 0x5045 << 2);
  if (hi2 != hi) { lo = rd (gGmuCp, 0x5044 << 2); hi = hi2; }
  return (uint64_t) hi << 32 | lo;
}
// Boost (s9gpuboost, level 4 = 520 MHz; 0 off): every 10 ms the governor checks native_adreno_wait_outer[4], which the fence-wait
// path bumps each time a CPU thread finds its fence still pending and sleeps. A new one means something waits on the GPU now, so it votes
// the boost level at once and holds it s9gpuholdms (100) ms before ondemand may lower it again. Ondemand alone missed bursty frames
// (m4-gpu116: 99.8 % at 257 MHz, frame waits to 46 ms against 21 ms at a fixed 520 MHz).
volatile uint32_t gGovBoosts;
void gpuGovernor (void *, wait_result_t)
{
  unsigned period = 50, minLevel = 1, maxLevel = 7, boostLevel = 4, holdMs = 100;
  PE_parse_boot_argn ("s9gpugovms", &period, sizeof (period));
  PE_parse_boot_argn ("s9gpuminlevel", &minLevel, sizeof (minLevel));
  PE_parse_boot_argn ("s9gpumaxlevel", &maxLevel, sizeof (maxLevel));
  PE_parse_boot_argn ("s9gpuboost", &boostLevel, sizeof (boostLevel));
  PE_parse_boot_argn ("s9gpuholdms", &holdMs, sizeof (holdMs));
  if (period < 10) period = 10;
  if (maxLevel > 7) maxLevel = 7;
  if (minLevel < 1) minLevel = 1;
  if (minLevel > maxLevel) minLevel = maxLevel;
  if (boostLevel > maxLevel) boostLevel = maxLevel;
  const unsigned tick = 10, ticksPerPeriod = (period + tick - 1) / tick;
  IOLog ("s9gpu: gov: simple_ondemand every %u ms, levels %u..%u (%u..%u MHz), boost to %u MHz on a fence wait for %u ms, from level %u\n",
         ticksPerPeriod * tick, minLevel, maxLevel, kGpuMhz[minLevel], kGpuMhz[maxLevel], boostLevel ? kGpuMhz[boostLevel] : 0, holdMs,
         gGpuLevel);
  auto vote = [] (unsigned level) {
    if (dcvsVote (gGmuCp, level, nullptr, nullptr, nullptr)) { gGpuLevel = level; gGovChanges = gGovChanges + 1; return true; }
    gGovFails = gGovFails + 1;
    return false;
  };
  // s9ddrtest=1 (2026-12-17, sh0a): does DDR follow the GPU's bandwidth vote? A Settings frame's GPU time stays ~54 ms whatever the GPU
  // clock (scroll9 710 MHz, gputime1 ~670, half1 ~300) and SH0's vote (sh0a) changed nothing, so the bus may sit where the boot left it.
  // Here, before the governor's first vote: the CPU copies 16 MB (past the 2 MB L3) three times at GPU level 1 (bus level 1, 1.6 GB/s)
  // and at level 7 (bus level 5, 7.2 GB/s), each after 50 ms to settle. "s9gpu: ddrtest: level L: best N MB/s (copies us ...)".
  {
    unsigned ddrTest = 0;
    PE_parse_boot_argn ("s9ddrtest", &ddrTest, sizeof (ddrTest));
    const size_t bytes = 16u << 20;
    uint8_t *src = ddrTest == 1 ? static_cast<uint8_t *> (IOMallocData (bytes)) : nullptr;
    uint8_t *dst = src ? static_cast<uint8_t *> (IOMallocData (bytes)) : nullptr;
    if (src && dst) {
      memset (src, 0x5a, bytes); memset (dst, 0, bytes);
      for (unsigned round = 0; round < 2; round++)
        for (unsigned li = 0; li < 2; li++) {
          const unsigned level = li ? 7 : 1;
          const bool ok = vote (level);
          IOSleep (50);
          uint64_t us[3] = {}, best = ~0ull;
          for (unsigned i = 0; i < 3; i++) {
            const uint64_t a0 = mach_absolute_time ();
            memcpy (dst, src, bytes);
            uint64_t ns = 0;
            absolutetime_to_nanoseconds (mach_absolute_time () - a0, &ns);
            us[i] = ns / 1000;
            if (us[i] < best) best = us[i];
          }
          IOLog ("s9gpu: ddrtest: round %u level %u (%u MHz, bus level %u)%s: best %llu MB/s (copies %llu %llu %llu us)\n", round, level,
                 kGpuMhz[level], kBwFor[level], ok ? "" : " NOT ACKED", (unsigned long long) (best ? (uint64_t) bytes * 1000000ull / best >> 20 : 0),
                 (unsigned long long) us[0], (unsigned long long) us[1], (unsigned long long) us[2]);
        }
    }
    if (src) IOFreeData (src, bytes);
    if (dst) IOFreeData (dst, bytes);
  }
  // s9memtest=1 (2026-12-22): what a busy CPU gets from the L3 and DDR. On CPU 5, after 400 ms of spinning (so its cluster is at the top), a
  // pointer chase through 1 MB (the L3) and 24 MB (DDR), one 64-byte line at a time in random order, and a 16 MB copy, with the L3 at UEFI's
  // step and at its top and the bus at levels 1 and 5. "s9gpu: memtest: ..."
  {
    unsigned memTest = 0;
    PE_parse_boot_argn ("s9memtest", &memTest, sizeof (memTest));
    const size_t bytes = 24u << 20;
    uint64_t *buf = memTest ? static_cast<uint64_t *> (IOMallocData (bytes)) : nullptr;
    if (buf && processor_array[5]) {
      thread_bind (processor_array[5]);
      IOSleep (2);
      auto since = [] (uint64_t a0) { uint64_t ns = 0; absolutetime_to_nanoseconds (mach_absolute_time () - a0, &ns); return ns; };
      auto chase = [&] (size_t size) {
        const uint32_t lines = uint32_t (size / 64);
        for (uint32_t i = 0; i < lines; i++) buf[i * 8] = i;
        uint32_t seed = 12345;
        for (uint32_t i = lines - 1; i > 0; i--) {   // Sattolo: one cycle through every line
          seed = seed * 1664525u + 1013904223u;
          const uint32_t j = uint32_t ((uint64_t (seed) * i) >> 32);
          const uint64_t x = buf[i * 8]; buf[i * 8] = buf[j * 8]; buf[j * 8] = x;
        }
        uint64_t at = 0;
        const uint32_t steps = 400000;
        for (uint32_t i = 0; i < lines && size <= (2u << 20); i++) at = buf[at * 8];   // warm
        const uint64_t a0 = mach_absolute_time ();
        for (uint32_t i = 0; i < steps; i++) at = buf[at * 8];
        const uint64_t ns = since (a0);
        return ns * 10 / steps + (at == ~0ull);
      };
      const unsigned l3Steps = native_s9_l3_force (-1);
      for (unsigned round = 0; round < 2; round++)
        for (unsigned c = 0; c < 4; c++) {
          const bool fastL3 = c & 1, fastBus = c & 2;
          for (uint64_t a0 = mach_absolute_time (); since (a0) < 400000000ull;) {}
          native_s9_l3_force (fastL3 ? int (l3Steps) - 1 : 7);
          const unsigned saved = native_s9_cpu_bus;
          native_s9_cpu_bus = fastBus ? 5 : 0;
          vote (1);
          for (uint64_t a0 = mach_absolute_time (); since (a0) < 30000000ull;) {}
          const uint64_t l3 = chase (1u << 20), ddr = chase (bytes);
          const uint64_t a0 = mach_absolute_time ();
          memcpy (buf, buf + (bytes / 16), bytes / 2);
          const uint64_t copy = since (a0);
          IOLog ("s9gpu: memtest: round %u L3 %s, bus %u: 1 MB %llu.%llu ns, 24 MB %llu.%llu ns, copy %llu MB/s, cpu %u MHz\n", round, fastL3 ? "top" : "step 7",
                 fastBus ? 5 : 1, l3 / 10, l3 % 10, ddr / 10, ddr % 10, copy ? (uint64_t (bytes / 2) * 1000000000ull / copy) >> 20 : 0, native_s9_therm_cpu_mhz (5));
          native_s9_cpu_bus = saved;
        }
      native_s9_l3_force (-1);
      thread_bind (nullptr);
      vote (gGpuLevel);
    }
    if (buf) IOFreeData (buf, bytes);
  }
  unsigned lastBus = native_s9_cpu_bus;
  uint64_t lastBusy = gpuBusyTicks (), lastNs = 0, holdUntil = 0, lastWaits = native_adreno_wait_outer[4];
  absolutetime_to_nanoseconds (mach_absolute_time (), &lastNs);
  // The home screen's clock hand draws many times a second and keeps the GPU 0.5 % busy: each wait on it brought the boost, so the GPU stood at 520 MHz
  // for as long as the screen was on (cam47). After a second below 3 % a wait no longer counts, until something busier comes.
  const unsigned quietAfter = 1000 / (ticksPerPeriod * tick);
  unsigned quiet = 0;
  for (unsigned n = 1;; n++) {
    const bool dark = s9Dark (kDarkClocks);
    s9DarkSleep (kDarkClocks, tick, tick * 10);
    uint64_t now = 0;
    absolutetime_to_nanoseconds (mach_absolute_time (), &now);
    gGovMs[gGpuLevel & 7] += dark ? tick * 10 : tick;
    const uint64_t waits = native_adreno_wait_outer[4];
    if (boostLevel && waits != lastWaits && quiet < quietAfter) {
      // Never above the camera's limit: with a limit below the boost this raised the clock and the governor lowered it again 26 times a second, and the
      // GPU hung within half a minute (cam53, cam54, s9camlimit=12123)
      const unsigned camMost = native_s9_camera_on ? native_s9_camera_limit % 10 : 0, boost = camMost && camMost < boostLevel ? camMost : boostLevel;
      if (gGpuLevel < boost && vote (boost)) gGovBoosts = gGovBoosts + 1;
      if (gGpuLevel >= boost) holdUntil = now + uint64_t (holdMs) * 1000000;
    }
    lastWaits = waits;
    const unsigned bus = native_s9_cpu_bus;
    if (bus != lastBus && vote (gGpuLevel)) lastBus = bus;
    if (n % ticksPerPeriod) continue;
    const uint64_t busy = gpuBusyTicks (), dBusy = busy - lastBusy, ticks = (now - lastNs) * 192 / 10000;   // ns -> 19.2 MHz ticks
    lastBusy = busy; lastNs = now;
    if (!ticks) continue;
    const uint32_t util = uint32_t (dBusy >= ticks ? 1000 : dBusy * 1000 / ticks);   // per mille
    gGovUtil = util;
    quiet = util < 30 ? quiet + (quiet < quietAfter) : 0;
    const unsigned cur = gGpuLevel;
    // s9camlimit (Sdm845Thermal.cpp): its last digit is the top level while the camera streams
    const unsigned camTop = native_s9_camera_on ? native_s9_camera_limit % 10 : 0, top = camTop && camTop < maxLevel ? camTop : maxLevel;
    unsigned target = top;
    if (util < 900) {
      const uint32_t want = kGpuMhz[cur] * util / 850;
      for (target = minLevel; target < top && kGpuMhz[target] < want; target++) {}
    }
    if (target < cur && cur <= top && now < holdUntil) target = cur;
    if (target != cur) vote (target);
  }
}
void govLog (unsigned s)
{
  IOLog ("s9gpu: gov %u s: level %u (%u MHz), busy %u.%u %%; ms at 257/342/414/520/596/675/710 MHz %u/%u/%u/%u/%u/%u/%u; %u changes "
         "(%u boosts), %u unacked\n", s, gGpuLevel, kGpuMhz[gGpuLevel & 7], gGovUtil / 10, gGovUtil % 10, gGovMs[1], gGovMs[2], gGovMs[3],
         gGovMs[4], gGovMs[5], gGovMs[6], gGovMs[7], gGovChanges, gGovBoosts, gGovFails);
}

IOReturn gpuRestart (void *, NativeAdrenoRing *ring, uint32_t completed);
bool gpuPublish ()
{
  phase ("G3: publish");
  NativeAdrenoVm *vm = NativeAdrenoGpuContextVm ();
  if (!vm) { IOLog ("s9gpu: G3: no GPU VM\n"); return false; }
  const NativeAdrenoRingClock clock { nullptr, ringNow, ringIdle };
  const IOReturn attached = gSubmit.attach (vm, &gRing);
  const IOReturn timer = gTimer.attach (&gTimerIo, gTimerGmu ? timeProbe () : NativeAdrenoTimeCp);
  const unsigned ias = NativeAdrenoGpuContextInputBits ();
  gDeviceInfo.va_size = ias > 32 ? (1ull << ias) - GpuClientVaStart : 0;
  // The board's GPU restart after a hang, before publication as sheng's (s9gpurecover=0: hangs are only counted)
  unsigned recover = 1;
  PE_parse_boot_argn ("s9gpurecover", &recover, sizeof (recover));
  if (recover && &native_adreno_set_restart) native_adreno_set_restart (gpuRestart, nullptr);
  {
    unsigned gov = 1;
    PE_parse_boot_argn ("s9gpugov", &gov, sizeof (gov));
    static bool started;
    if (gov && !started && gGmuCp && gGpuLevel) {
      if (!gDcvsLock) gDcvsLock = IOLockAlloc ();
      thread_t th;
      if (gDcvsLock && kernel_thread_start (gpuGovernor, nullptr, &th) == KERN_SUCCESS) { started = true; thread_deallocate (th); }
    }
  }
  // s9gpustall=0: the driver's stall handler takes only its snapshot. Its stages are the A740's (a write pointer kick with a TLB drop after
  // 50 ms without CP progress, then a GBIF halt, a block the A630 does not have), and a compute job holds the CP on CP_EXEC_CS throughout
  unsigned stall = 1;
  PE_parse_boot_argn ("s9gpustall", &stall, sizeof (stall));
  if (&native_adreno_stall_stages_off) native_adreno_stall_stages_off = stall ? 0 : 1;
  // s9touch=0: every submission and completion cleans every imported surface (16 MB a frame, 3.7 ms); s9touchaudit=N checks skipped pages
  unsigned touch = 1;
  PE_parse_boot_argn ("s9touch", &touch, sizeof (touch));
  PE_parse_boot_argn ("s9touchaudit", &gTouchAudit, sizeof (gTouchAudit));
  if (touch && &native_adreno_take_touched) native_adreno_take_touched = takeTouched;
  const IOReturn published = attached ? attached :
    native_adreno_publish (vm, &gSubmit, &gRing, &clock, timer ? nullptr : &gTimer, &gDeviceInfo, ias, 36);
  IOService *svc = published ? nullptr : native_adreno_published_service ();
  IOLog ("s9gpu: G3: publish: submit attach %#x, timer %#x, published %#x, service %p; input bits %u\n", attached, timer, published,
         svc, ias);
  native_s9_ufs_log_flush ();
  if (!svc) return false;
  unsigned metal = 0;
  PE_parse_boot_argn ("s9gpumetal", &metal, sizeof (metal));
  if (metal == 1) {
    thread_t monitor = nullptr;   // it publishes the AGXAccelerator, then follows the plugin
    if (kernel_thread_start (metalMonitor, nullptr, &monitor) == KERN_SUCCESS) thread_deallocate (monitor);
  }
  unsigned irqOn = 1;
  PE_parse_boot_argn ("s9gpuirq", &irqOn, sizeof (irqOn));
  PE_parse_boot_argn ("s9gpusqestat", &gSqeStat, sizeof (gSqeStat));
  PE_parse_boot_argn ("s9gpustopped", &gMarkStopped, sizeof (gMarkStopped));
  if (irqOn) {
    uint32_t readback = 0;
    uint64_t router = ~0ull;
    const IOReturn a = armcpu_spi_attach (332, false, gpuIrq, nullptr, &readback, &router);
    spinUs (2000);
    IOLog ("s9gpu: G3c: SPI 300 attach %#x: GICD group %u enabled %u edge %u priority %#x, route %#llx; %u interrupts since (status "
           "seen %#x, now %#x)\n", a, readback & 1, (readback >> 1) & 1, (readback >> 2) & 1, readback >> 8,
           (unsigned long long) router, gIrqCount, gIrqSeen, rd (gRingGpu, 0x201 << 2));
  }
  // s9gpuibscan=1: the driver walks every submission's IBs for a GPU address below the clients' window (NativeAdreno-zzzz-ib-scan.patch)
  {
    unsigned scan = 0;
    PE_parse_boot_argn ("s9gpuibscan", &scan, sizeof (scan));
    if (scan) native_adreno_dram_read32 = scanRead32;
    native_adreno_ib_scan_on = scan;
  }
  // s9gpuhangtest=<s>: that long after publication, one hanging job through a user client of its own (clientRound's hang mode)
  static unsigned hangAfter;
  hangAfter = 0;
  PE_parse_boot_argn ("s9gpuhangtest", &hangAfter, sizeof (hangAfter));
  if (hangAfter) {
    static IOService *hangSvc;
    hangSvc = svc;
    thread_t tester = nullptr;
    if (kernel_thread_start ([] (void *, wait_result_t) {
          IOSleep (hangAfter * 1000);
          IOLog ("s9gpu: hang test: submitting\n");
          native_s9_ufs_log_flush ();
          const int r = clientRound (hangSvc, 100, true);
          IOLog ("s9gpu: hang test: %d of 4 checks\n", r);
          native_s9_ufs_log_flush ();
          // s9gpuhangagain=<s>: the same test again that long after the first (two faults in a row, g5p)
          unsigned again = 0;
          PE_parse_boot_argn ("s9gpuhangagain", &again, sizeof (again));
          if (again) {
            IOSleep (again * 1000);
            IOLog ("s9gpu: hang test: submitting again\n");
            native_s9_ufs_log_flush ();
            const int r2 = clientRound (hangSvc, 101, true);
            IOLog ("s9gpu: hang test: second: %d of 4 checks\n", r2);
            native_s9_ufs_log_flush ();
          }
        }, nullptr, &tester) == KERN_SUCCESS) thread_deallocate (tester);
  }
  const int v1 = clientRound (svc, 1);
  const int v2 = clientRound (svc, 2);   // the slot recycles after clientClose
  uint32_t closed = 0;
  const uint32_t opened = native_adreno_publish_stats (&closed);
  IOLog ("s9gpu: G3: user client rounds %d/%d of 4 dwords%s; opened %u closed %u\n", v1, v2,
         v1 == 4 && v2 == 4 ? ": the user-client path runs on the A630" : "", opened, closed);
  IOLog ("s9gpu: G3c: %u GPU interrupts (status seen %#x); fence wake: delivered %llu, with the fence bit %llu, passes %llu, woken by "
         "a pass %llu, slept %llu, deadline %llu, periodic %llu\n", gIrqCount, gIrqSeen,
         (unsigned long long) native_adreno_fence_wake[0], (unsigned long long) native_adreno_fence_wake[1],
         (unsigned long long) native_adreno_fence_wake[2], (unsigned long long) native_adreno_fence_wake[3],
         (unsigned long long) native_adreno_fence_wake[4], (unsigned long long) native_adreno_fence_wake[5],
         (unsigned long long) native_adreno_fence_wake[6]);
  return true;
}

uint32_t pm4Parity (uint32_t v)
{
  v ^= v >> 16; v ^= v >> 8; v ^= v >> 4;
  return (0x9669u >> (v & 0xf)) & 1;
}
uint32_t pkt7 (uint32_t op, uint32_t count)
{
  return 0x70000000u | count | (pm4Parity (count) << 15) | ((op & 0x7f) << 16) | (pm4Parity (op) << 23);
}

// ---- The zap shader (sheng's GpuPowerProbe zapAndSecure, for SDM845): SCM PAS 13 init_image with the ELF header and hash segment,
// mem_setup over the reserved region (sdm845.dtsi gpu_mem 0x8c415000, 8 KiB; UEFI's "IPA and GPU" reserve covers it), the segment
// copy, auth_and_reset. TrustZone then lets the CP leave secure mode (CP_SET_SECURE_MODE 0) ----

extern "C" const uint8_t s9_a630_zap[], s9_a630_zap_end[];
const uint64_t kZapPhys = 0x8c415000, kZapBytes = 0x2000;
const uint32_t kGpuPasId = 13;

struct ScmRes { int64_t a0; uint64_t a1; unsigned resumes; };
// SIP SMC (qcom_scm-smc.c): x0 function, x1 arginfo, x2.. arguments. INTERRUPTED (1) resumes with x0 = 1 and the returned x6;
// V2_EBUSY (-12) retries after 30 ms, at most 20 times
ScmRes scmCall (uint64_t fn, uint64_t arginfo, uint64_t p0, uint64_t p1, uint64_t p2)
{
  uint64_t first = fn, a6 = 0;
  for (unsigned resume = 0, busy = 0; resume < 10000;) {
    register uint64_t x0 asm ("x0") = first, x1 asm ("x1") = arginfo, x2 asm ("x2") = p0, x3 asm ("x3") = p1;
    register uint64_t x4 asm ("x4") = p2, x5 asm ("x5") = 0, x6 asm ("x6") = a6, x7 asm ("x7") = 0;
    __asm__ volatile ("smc #0" : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3), "+r"(x4), "+r"(x5), "+r"(x6), "+r"(x7)
                      :: "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "memory");
    if (x0 == 1) { first = 1; a6 = x6; ++resume; continue; }
    if (int64_t (x0) == -12 && busy++ < 20) { first = fn; a6 = 0; spinUs (30000); continue; }
    return ScmRes { int64_t (x0), x1, resume };
  }
  return ScmRes { -1000, 0, 10000 };
}
constexpr uint64_t scmPil (uint32_t cmd) { return 0x42000000u | (0x02u << 8) | cmd; }   // SMC64, SIP, svc 2 (PIL)
uint32_t le32 (const uint8_t *p) { return uint32_t (p[0]) | uint32_t (p[1]) << 8 | uint32_t (p[2]) << 16 | uint32_t (p[3]) << 24; }
uint16_t le16 (const uint8_t *p) { return uint16_t (p[0] | p[1] << 8); }

// s9gpuzap: 0 off, 1 through init_image, 2 through mem_setup and the copy, 3 (default) through auth_and_reset. 0 when it worked
int zapLoad (unsigned limit)
{
  const uint8_t *fw = s9_a630_zap;
  const uint64_t size = uint64_t (s9_a630_zap_end - s9_a630_zap);
  if (size < 52 || fw[0] != 0x7f || fw[1] != 'E' || fw[2] != 'L' || fw[3] != 'F' || fw[4] != 1) return -1;
  const uint32_t phoff = le32 (fw + 28);
  const unsigned phent = le16 (fw + 42), phnum = le16 (fw + 44);
  if (phent != 32 || phnum < 2 || phnum > 16 || phoff + uint64_t (phnum) * 32 > size) return -2;
  auto ph = [&] (unsigned i, unsigned field) { return le32 (fw + phoff + i * 32 + field * 4); };   // type off va pa filesz memsz flags
  if (ph (0, 0) == 1) return -3;
  unsigned hash = 0;
  for (unsigned i = 1; i < phnum && !hash; ++i) if (((ph (i, 6) >> 24) & 7) == 2) hash = i;
  if (!hash) return -4;
  uint64_t lo = ~0ull, hi = 0;
  bool relocate = false;
  for (unsigned i = 0; i < phnum; ++i) {
    if (ph (i, 0) != 1 || ((ph (i, 6) >> 24) & 7) == 2 || !ph (i, 5)) continue;
    if (ph (i, 6) & (1u << 27)) relocate = true;
    lo = lo < ph (i, 3) ? lo : ph (i, 3);
    const uint64_t end = (uint64_t (ph (i, 3)) + ph (i, 5) + 0xfff) & ~0xfffull;
    hi = hi > end ? hi : end;
  }
  if (lo >= hi || hi - lo > kZapBytes) return -5;
  const uint64_t ehdr = ph (0, 4), hashBytes = ph (hash, 4), hashOff = ph (hash, 1);
  if (ehdr > size || hashOff + hashBytes > size || ehdr + hashBytes > 0x4000) return -6;
  // The metadata: physically contiguous, 4K aligned and uncached (qcom_scm_pas_init_image: TZ protects it during the call, and a cached
  // alias would be an XPU violation). m4-gpu36: a buffer below 4 GiB couldn't be allocated; m4-gpu37: init_image with one at
  // 0x107e92000 never returned (this TZ seems to take 32-bit addresses). So it goes in mainline's ipa_fw_mem (0x8c400000, 64 KiB, in
  // UEFI's "IPA and GPU" reserve): nothing loads IPA here. s9gpuzapmeta=<address> picks another
  const size_t metaBytes = size_t ((ehdr + hashBytes + 0xfff) & ~0xfffull);
  uint64_t metaPa = 0x8c400000;
  PE_parse_boot_argn ("s9gpuzapmeta", &metaPa, sizeof (metaPa));
  if (metaBytes > 0x10000) return -7;
  {
    IOMemoryMap *mmap;
    const uintptr_t m = mapPhys (metaPa, metaBytes, &mmap);
    if (!m) return -8;
    volatile uint8_t *mb = reinterpret_cast<volatile uint8_t *> (m);
    for (size_t b = 0; b < metaBytes; ++b) mb[b] = 0;
    for (uint64_t b = 0; b < ehdr; ++b) mb[b] = fw[b];
    for (uint64_t b = 0; b < hashBytes; ++b) mb[ehdr + b] = fw[hashOff + b];
    __asm__ volatile ("dsb sy" ::: "memory");
    mmap->release ();                   // no CPU mapping while TZ protects it
  }
  IOLog ("s9gpu: zap: %llu bytes, %u headers, hash %u (%llu bytes), load %#llx-%#llx%s; metadata at %#llx\n", (unsigned long long) size,
         phnum, hash, (unsigned long long) hashBytes, (unsigned long long) lo, (unsigned long long) hi, relocate ? " relocatable" : "",
         (unsigned long long) metaPa);
  if (!limit) return -20;
  phase ("zap: init_image (SMC)");
  ScmRes r = scmCall (scmPil (0x01), 2 | (2u << 6), kGpuPasId, metaPa, 0);   // ARGS(2, VAL, RW)
  IOLog ("s9gpu: zap: init_image a0 %lld a1 %#llx (%u resumes)\n", (long long) r.a0, (unsigned long long) r.a1, r.resumes);
  if (r.a0 || r.a1) return -21;
  if (limit < 2) return -22;
  if (relocate) {
    phase ("zap: mem_setup (SMC)");
    r = scmCall (scmPil (0x02), 3, kGpuPasId, kZapPhys, hi - lo);
    IOLog ("s9gpu: zap: mem_setup a0 %lld a1 %#llx (%u resumes)\n", (long long) r.a0, (unsigned long long) r.a1, r.resumes);
    if (r.a0 || r.a1) return -23;
  }
  phase ("zap: segment copy");
  {
    IOMemoryMap *zmap;
    const uintptr_t region = mapPhys (kZapPhys, kZapBytes, &zmap);
    if (!region) return -24;
    volatile uint8_t *z = reinterpret_cast<volatile uint8_t *> (region);
    const uint64_t base = relocate ? lo : kZapPhys;
    for (unsigned i = 0; i < phnum; ++i) {
      if (ph (i, 0) != 1 || ((ph (i, 6) >> 24) & 7) == 2 || !ph (i, 5)) continue;
      const uint64_t at = uint64_t (ph (i, 3)) - base, file = ph (i, 4), mem = ph (i, 5), off = ph (i, 1);
      if (ph (i, 3) < base || at + mem > kZapBytes || file > mem || off + file > size) { zmap->release (); return -25; }
      for (uint64_t b = 0; b < file; ++b) z[at + b] = fw[off + b];
      for (uint64_t b = file; b < mem; ++b) z[at + b] = 0;
    }
    __asm__ volatile ("dsb sy" ::: "memory");
    zmap->release ();                    // no CPU mapping left when TZ takes the region
  }
  if (limit < 3) return -26;
  phase ("zap: auth_and_reset (SMC)");
  r = scmCall (scmPil (0x05), 1, kGpuPasId, 0, 0);                            // ARGS(1)
  IOLog ("s9gpu: zap: auth_and_reset a0 %lld a1 %#llx (%u resumes)\n", (long long) r.a0, (unsigned long long) r.a1, r.resumes);
  if (r.a0 || r.a1) return -27;
  return 0;
}

// The rest of Linux's a6xx hw_init for the A630 (v6.12) after the GMU is up: the registers, up to CP_SQE_INSTR_BASE. gpuCp runs it at
// bring-up, gpuRestart again after the RBBM reset of a recovery, as a6xx_recover's msm_gpu_hw_init does.
void a630HwInit (uintptr_t gpu, uintptr_t gmuCp, uint64_t sqeVa)
{
  auto r = [gpu] (unsigned d) { return rd (gpu, d << 2); };
  auto w = [gpu] (unsigned d, uint32_t v) { wr (gpu, d << 2, v); };
  auto w64 = [&] (unsigned d, uint64_t v) { w (d, uint32_t (v)); w (d + 1, uint32_t (v >> 32)); };
  // The rest of Linux's a6xx hw_init for the A630 (v6.12), each on by default and off with its boot-arg = 0:
  // s9gpuhwcg (a6xx_set_hwcg), s9gpuubwc (a6xx_set_ubwc_config), s9gpuprotect (a6xx_set_cp_protect), s9gpuintmask (RBBM_INT_0_MASK)
  unsigned hwcgOn = 1, ubwcOn = 1, protectOn = 1, intMaskOn = 1;
  PE_parse_boot_argn ("s9gpuhwcg", &hwcgOn, sizeof (hwcgOn));
  PE_parse_boot_argn ("s9gpuubwc", &ubwcOn, sizeof (ubwcOn));
  PE_parse_boot_argn ("s9gpuprotect", &protectOn, sizeof (protectOn));
  PE_parse_boot_argn ("s9gpuintmask", &intMaskOn, sizeof (intMaskOn));
  w (0xf803, 0); w64 (0xf800, 0); w (0xf802, 0);                       // SECVID_TSB_CNTL, TRUSTED_BASE, TRUSTED_SIZE
  static const uint16_t addrMode[] = { 0x842, 0xc01, 0x8601, 0x8e05, 0x9e01, 0xbe05, 0xa601, 0x9601, 0xe00, 0xae01, 0xb601, 0xf810 };
  for (uint16_t d : addrMode) w (d, 1);                                // the ADDR_MODE_CNTLs: 64-bit addresses
  if (hwcgOn && gmuCp) {
    // a6xx_set_hwcg (gpu, true) with a630_hwcg (a6xx_catalog.c): the GMU's CGC mode (gmu_cgc_mode 0x20202), delay 0x10111 and
    // hysteresis 0x5555 (A630 is not a615-family), the SP clock off while the table is written, then RBBM_CLOCK_CNTL 0x8aa8aa02.
    // Offsets from a6xx.xml; the zeta A660 table (unixnu-ref/zeta) agrees on each block's base
    struct Cg { uint16_t reg; uint8_t n; uint32_t v; };                // n consecutive instances (SP0..3, TP0..3, RB0..3, CCU0..3)
    static const Cg cg[] = {
      { 0xb0, 4, 0x22222222 }, { 0xb4, 4, 0x02022220 }, { 0xb8, 4, 0x00000080 }, { 0xbc, 4, 0x0000f3cf },          // SP
      { 0xc0, 4, 0x02222222 }, { 0xc4, 4, 0x22222222 }, { 0xc8, 4, 0x22222222 }, { 0xcc, 4, 0x00022222 },          // TP CNTL..CNTL4
      { 0xe0, 4, 0x77777777 }, { 0xe4, 4, 0x77777777 }, { 0xe8, 4, 0x77777777 }, { 0xec, 4, 0x00077777 },          // TP HYST..HYST4
      { 0xd0, 4, 0x11111111 }, { 0xd4, 4, 0x11111111 }, { 0xd8, 4, 0x11111111 }, { 0xdc, 4, 0x00011111 },          // TP DELAY..DELAY4
      { 0x10b, 1, 0x22222222 }, { 0x10c, 1, 0x22222222 }, { 0x10d, 1, 0x22222222 }, { 0x10e, 1, 0x00222222 },      // UCHE CNTL..CNTL4
      { 0x110, 1, 0x00000004 }, { 0x10f, 1, 0x00000002 },                                                          // UCHE HYST, DELAY
      { 0xf0, 4, 0x22222222 }, { 0xf4, 4, 0x00002222 }, { 0xf8, 4, 0x00002220 }, { 0x100, 4, 0x00040f00 },         // RB, CCU
      { 0x104, 1, 0x05022022 }, { 0x105, 1, 0x00005555 }, { 0x106, 1, 0x00000011 }, { 0x107, 1, 0x00445044 },      // RAC
      { 0x108, 1, 0x04222222 }, { 0x114, 1, 0x00222222 }, { 0x111, 1, 0x00002222 },                                // TSE_RAS_RBBM, MODE_GPC, MODE_VFD
      { 0x10a, 1, 0x00000000 }, { 0x116, 1, 0x04104004 }, { 0x113, 1, 0x00000000 },                                // HYST TSE, GPC, VFD
      { 0x11c, 1, 0x00000000 }, { 0x109, 1, 0x00004000 }, { 0x115, 1, 0x00000200 }, { 0x112, 1, 0x00002222 },      // DELAY HLSQ, TSE, GPC, VFD
      { 0x117, 1, 0x00000002 }, { 0x11b, 1, 0x00002222 },                                                          // DELAY_HLSQ_2, MODE_HLSQ
      { 0x118, 1, 0x00000222 }, { 0x119, 1, 0x00000111 }, { 0x11a, 1, 0x00000555 },                                // GMU_GX
    };
    wr (gmuCp, 0x9309 << 2, 0x00020202);                               // GPU_GMU_AO_GMU_CGC_MODE_CNTL
    wr (gmuCp, 0x930a << 2, 0x00010111);                               // _DELAY_CNTL
    wr (gmuCp, 0x930b << 2, 0x00005555);                               // _HYST_CNTL
    const uint32_t before = r (0xae);
    unsigned writes = 0;
    if (before != 0x8aa8aa02) {
      wr (gmuCp, 0x80 << 2, rd (gmuCp, 0x80 << 2) & ~1u);              // GPU_GMU_GX_SPTPRAC_CLOCK_CONTROL: SP clock off
      for (const Cg &c : cg)
        for (unsigned i = 0; i < c.n; i++, writes++) w (c.reg + i, c.v);
      wr (gmuCp, 0x80 << 2, rd (gmuCp, 0x80 << 2) | 1u);               // SP clock on
      w (0xae, 0x8aa8aa02);                                            // RBBM_CLOCK_CNTL
    }
    unsigned bad = 0;
    for (const Cg &c : cg)
      for (unsigned i = 0; i < c.n; i++)
        if (r (c.reg + i) != c.v) {
          if (bad++ < 4) IOLog ("s9gpu: G2: hwcg %#x reads %#x, wrote %#x\n", c.reg + i, r (c.reg + i), c.v);
        }
    IOLog ("s9gpu: G2: hwcg: RBBM_CLOCK_CNTL %#x -> %#x (want 0x8aa8aa02), %u writes, %u read back different; CGC mode %#x delay %#x "
           "hyst %#x; SPTPRAC clock %#x; RBBM status %#x\n", before, r (0xae), writes, bad, rd (gmuCp, 0x9309 << 2),
           rd (gmuCp, 0x930a << 2), rd (gmuCp, 0x930b << 2), rd (gmuCp, 0x80 << 2), r (0x210));
  }
  w (0x10, 3);                                                         // RBBM_VBIF_CLIENT_QOS_CNTL
  w (0x302a, 9);                                                       // VBIF_GATE_OFF_WRREQ_EN (a630)
  w (0x50b, 0xffffffff);                                               // RBBM_PERFCTR_GPU_BUSY_MASKED
  w64 (0xe05, 0x0001ffffffffffc0ULL);                                  // UCHE_WRITE_RANGE_MAX
  w64 (0xe09, 0x0001fffffffff000ULL);                                  // UCHE_TRAP_BASE
  w64 (0xe07, 0x0001fffffffff000ULL);                                  // UCHE_WRITE_THRU_BASE
  w64 (0xe0b, 0x100000); w64 (0xe0d, 0x100000 + 0x100000 - 1);         // UCHE_GMEM_RANGE (1 MiB of GMEM)
  w (0xe18, 0x804); w (0xe17, 4);                                      // UCHE_FILTER_CNTL, UCHE_CACHE_WAYS
  w (0x8c2, 0x010000c0); w (0x8c1, 0x8040362c);                        // CP_ROQ_THRESHOLDS_2, _1
  w (0x8c3, 128);                                                      // CP_MEM_POOL_SIZE
  w (0x9e00, 0x00180000);                                              // PC_DBG_ECO_CNTL: a630's primitive FIFO threshold
  w (0x98d, 1);                                                        // CP_AHB_CNTL
  w (0x500, 1);                                                        // RBBM_PERFCTR_CNTL
  if (gmuCp) {                                                         // a6xx_hw_init: "Enable the power counter"
    wr (gmuCp, 0x5041 << 2, (rd (gmuCp, 0x5041 << 2) & ~0xffu) | (1u << 5));   // GMU_CX_GMU_POWER_COUNTER_SELECT_0
    wr (gmuCp, 0x5040 << 2, 1);                                        // GMU_CX_GMU_POWER_COUNTER_ENABLE
  }
  if (ubwcOn) {
    // a6xx_set_ubwc_config with a6xx_calc_ubwc_config's defaults (no A630 case): highest bank bit 15 (hbb_lo 2, hbb_hi 0), swizzle 6
    // (UBWC mode 0, level-2 swizzling on), no AMSBC, predicator, min access length or UAV flag. RBBM_NC_MODE_CNTL (macrotile 0) is
    // left at its reset value
    w (0x8e08, 2U << 1);                                               // RB_NC_MODE_CNTL
    w (0xb604, 2U << 1);                                               // TPL1_NC_MODE_CNTL
    w (0xae02, 2U << 1);                                               // SP_NC_MODE_CNTL
    w (0xe01, 2U << 21);                                               // UCHE_MODE_CNTL
    IOLog ("s9gpu: G2: ubwc: RB %#x TPL1 %#x SP %#x UCHE %#x (want 0x4 0x4 0x4 0x400000)\n", r (0x8e08), r (0xb604), r (0xae02),
           r (0xe01));
  }
  w (0x1f, (1U << 30) | 0x1fffff);                                     // RBBM_INTERFACE_HANG_INT_CNTL
  w (0xe19, (1U << 7) | 1);                                            // UCHE_CLIENT_PF
  if (protectOn) {
    // a6xx_set_cp_protect with a630_protect_regs (count = count_max = 32): CP_PROTECT_CNTL ACCESS_PROT_EN | FAULT_ON_VIOL_EN |
    // LAST_SPAN_INF_RANGE, then CP_PROTECT(0..30), and the last entry (0x11c00, the infinite span) in CP_PROTECT(31)
    auto nordwr = [] (uint32_t reg, uint32_t len) { return (1U << 31) | ((len & 0x3fff) << 18) | (reg & 0x3ffff); };
    auto rdonly = [] (uint32_t reg, uint32_t len) { return ((len & 0x3fff) << 18) | (reg & 0x3ffff); };
    const uint32_t prot[32] = {
      rdonly (0x00000, 0x04ff), rdonly (0x00501, 0x0005), rdonly (0x0050b, 0x02f4), nordwr (0x0050e, 0), nordwr (0x00510, 0),
      nordwr (0x00534, 0), nordwr (0x00800, 0x0082), nordwr (0x008a0, 0x0008), nordwr (0x008ab, 0x0024), rdonly (0x008de, 0x00ae),
      nordwr (0x00900, 0x004d), nordwr (0x0098d, 0x0272), nordwr (0x00e00, 0x0001), nordwr (0x00e03, 0x000c), nordwr (0x03c00, 0x00c3),
      rdonly (0x03cc4, 0x1fff), nordwr (0x08630, 0x01cf), nordwr (0x08e00, 0), nordwr (0x08e08, 0), nordwr (0x08e50, 0x001f),
      nordwr (0x09624, 0x01db), nordwr (0x09e70, 0x0001), nordwr (0x09e78, 0x0187), nordwr (0x0a630, 0x01cf), nordwr (0x0ae02, 0),
      nordwr (0x0ae50, 0x032f), nordwr (0x0b604, 0), nordwr (0x0be02, 0x0001), nordwr (0x0be20, 0x17df), nordwr (0x0f000, 0x0bff),
      rdonly (0x0fc00, 0x1fff), nordwr (0x11c00, 0) };
    w (0x84f, (1U << 0) | (1U << 1) | (1U << 3));                     // CP_PROTECT_CNTL
    for (unsigned i = 0; i < 32; i++) w (0x850 + i, prot[i]);          // CP_PROTECT(i)
    unsigned bad = 0;
    for (unsigned i = 0; i < 32; i++) if (r (0x850 + i) != prot[i]) bad++;
    IOLog ("s9gpu: G2: cp protect: cntl %#x, 32 entries (%u read back different; [0] %#x [31] %#x); status %#x\n", r (0x84f), bad,
           r (0x850), r (0x86f), r (0x824));
  }
  if (intMaskOn) {
    // A6XX_INT_MASK: CP_AHB_ERROR 1, ATB_ASYNCFIFO_OVERFLOW 6, CP_HW_ERROR 9, CP_IB2 13, CP_IB1 14, CP_RB 15, CP_CACHE_FLUSH_TS 20,
    // ATB_BUS_OVERFLOW 22, HANG_DETECT 23, UCHE_OOB_ACCESS 24, UCHE_TRAP_INTR 25. Nothing takes SPI 300 yet: the GIC keeps it disabled
    const uint32_t mask = (1U << 1) | (1U << 6) | (1U << 9) | (1U << 13) | (1U << 14) | (1U << 15) | (1U << 20) | (1U << 22) |
                          (1U << 23) | (1U << 24) | (1U << 25);
    w (0x37, 0xffffffff);                                              // RBBM_INT_CLEAR_CMD: what the GMU boot left
    w (0x38, mask);                                                    // RBBM_INT_0_MASK
    IOLog ("s9gpu: G2: int mask %#x (want %#x), status %#x\n", r (0x38), mask, r (0x201));
  }
  w64 (0x830, sqeVa);                                                  // CP_SQE_INSTR_BASE
}
uint64_t gSqeVa;          // where the SQE microcode is for the GPU, for gpuRestart
uintptr_t gGmuCp;         // the GMU's registers, kept mapped

void gpuCp (uintptr_t smmu)
{
  IOMemoryMap *gpuMap;
  const uintptr_t gpu = mapPhys (0x5000000, 0x40000, &gpuMap);
  if (!gpu) { IOLog ("s9gpu: G2: no GPU mapping\n"); return; }
  auto r = [gpu] (unsigned d) { return rd (gpu, d << 2); };
  auto w = [gpu] (unsigned d, uint32_t v) { wr (gpu, d << 2, v); };
  auto w64 = [&] (unsigned d, uint64_t v) { w (d, uint32_t (v)); w (d + 1, uint32_t (v >> 32)); };
  const size_t sqeBytes = size_t (s9_a630_sqe_end - s9_a630_sqe);
  if (sqeBytes < 8 || sqeBytes - 4 > kRbOff) { IOLog ("s9gpu: G2: no SQE microcode built in (%zu bytes)\n", sqeBytes); return; }

  // Where the CP's buffers are, for the CPU and the GPU. s9gpu<=6: one hand-built buffer at GPU 0x40000000 through bank 1.
  // s9gpu=7 (G3b): Adreno740's own GPU context (NativeAdrenoGpuContext): its table, bank 1 and the GPU's streams, and its kernel
  // buffers at the driver's GPU addresses, mapped write-combined for the CPU as the driver asks
  const bool viaContext = gLevel >= 7;
  const uintptr_t cb = smmu + 0x9000;
  uint8_t *sqeCpu, *ringCpu, *fenceCpu, *scratchCpu;
  uint64_t sqeVa, ringVa, fenceVa, scratchVa;
  size_t ringBytes, fenceBytes;
  if (viaContext) {
    if (!gpuContext (smmu, &sqeCpu, &sqeVa, &ringCpu, &ringVa, &ringBytes, &fenceCpu, &fenceVa, &fenceBytes, &scratchCpu, &scratchVa)) {
      gpuMap->release ();
      return;
    }
    memcpy (sqeCpu, s9_a630_sqe + 4, sqeBytes - 4);
    __asm__ volatile ("dsb sy" ::: "memory");
    unsigned bad = 0;
    for (size_t i = 0; i < sqeBytes - 4; i++) if (sqeCpu[i] != s9_a630_sqe[4 + i]) bad++;
    IOLog ("s9gpu: G3: SQE %zu bytes at GPU %#llx (%u bytes read back different), ring %#llx (%zu bytes), memptrs %#llx, scratch %#llx; "
           "cb1 sctlr %#x fsr %#x\n", sqeBytes - 4, (unsigned long long) sqeVa, bad, (unsigned long long) ringVa, ringBytes,
           (unsigned long long) fenceVa, (unsigned long long) scratchVa, rd (cb, 0), rd (cb, 0x58));
    if (bad) { gpuMap->release (); return; }
  } else {
    IOBufferMemoryDescriptor *mem = IOBufferMemoryDescriptor::inTaskWithOptions (
      kernel_task, IOOptionBits (kIODirectionInOut) | IOOptionBits (kIOMemoryPhysicallyContiguous) | IOOptionBits (kIOMemoryMapperNone),
      3 * 4096 + kGpuBytes, 4096);
    if (!mem) { IOLog ("s9gpu: G2: no buffer\n"); return; }
    uint8_t *base = static_cast<uint8_t *> (mem->getBytesNoCopy ());
    const uint64_t pa = mem->getPhysicalSegment (0, nullptr, kIOMemoryMapperNone), dataPa = pa + 3 * 4096;
    bzero (base, 3 * 4096 + kGpuBytes);
    uint64_t *l1 = reinterpret_cast<uint64_t *> (base), *l2 = l1 + 512, *l3 = l2 + 512;
    l1[kGpuVa >> 30] = (pa + 4096) | 3;
    l2[(kGpuVa >> 21) & 511] = (pa + 2 * 4096) | 3;
    for (unsigned i = 0; i < kGpuBytes / 4096; i++) l3[i] = (dataPa + i * 4096ULL) | (1ULL << 10) | (1ULL << 6) | 3;
    uint8_t *data = base + 3 * 4096;
    // Linux's adreno_fw_create_bo: the microcode without its first dword
    memcpy (data, s9_a630_sqe + 4, sqeBytes - 4);
    const uint32_t *sqe = reinterpret_cast<const uint32_t *> (data);
    cleanRange (base, 3 * 4096 + kGpuBytes);
    wr (cb, 0x0, 0);
    wr (cb, 0x20, uint32_t (pa)); wr (cb, 0x24, uint32_t (pa >> 32));
    wr (cb, 0x10, 5U | (7U << 15));
    wr (cb, 0x30, 32U | (1U << 23));
    wr (cb, 0x38, 0x44);
    wr (cb, 0x58, rd (cb, 0x58));
    wr (smmu, 0x1004, 1U << 16);                 // CBAR 1: stage 1
    wr (smmu, 0x1804, 1U);                       // CBA2R 1: VA64
    wr (cb, 0x618, 0); wr (cb, 0x7f0, 0);
    for (unsigned spin = 0; spin < 100000 && (rd (cb, 0x7f4) & 1); spin++) {}
    wr (cb, 0x0, 1U | (1U << 5) | (1U << 6));
    wr (smmu, 0xc04, 1);                         // S2CR 1: translate, context bank 1
    wr (smmu, 0x804, 0x80000000u);               // SMR 1: valid, stream 0
    IOLog ("s9gpu: G2: buffer at %#llx (GPU %#x: SQE %zu bytes, version words %#x %#x; ring +%#x; scratch +%#x); cb1 sctlr %#x fsr %#x\n",
           (unsigned long long) dataPa, kGpuVa, sqeBytes - 4, sqe[0], sqe[1], kRbOff, kScratchOff, rd (cb, 0), rd (cb, 0x58));

    sqeCpu = data; sqeVa = kGpuVa;
    ringCpu = data + kRbOff; ringVa = kGpuVa + kRbOff; ringBytes = kRbBytes;
    fenceCpu = data + kFenceOff; fenceVa = kGpuVa + kFenceOff; fenceBytes = kFenceBytes;
    scratchCpu = data + kScratchOff; scratchVa = kGpuVa + kScratchOff;
  }

  phase ("G2: hw_init registers");
  IOMemoryMap *gmuMapCp = nullptr;
  const uintptr_t gmuCp = mapPhys (0x506a000, 0x30000, &gmuMapCp);    // Linux's a6xx_gmu.xml dword offsets (KGSL's minus 0x1a800)
  gTimerGmu = gmuCp;                                                   // kept mapped, for the timer
  gGmuCp = gmuCp; gSqeVa = sqeVa;
  a630HwInit (gpu, gmuCp, sqeVa);
  unsigned intMaskOn = 1;                                              // a630HwInit's RBBM_INT_0_MASK, for the interrupt check below
  PE_parse_boot_argn ("s9gpuintmask", &intMaskOn, sizeof (intMaskOn));
  // G3a (s9gpu=6): the ring is Adreno740's NativeAdrenoRing with the A6XX fence (package/NativeAdreno-a6xx-fence.patch), on the same
  // 8 KiB at +0x8000; its fence page (msm_rbmemptrs: +0 rptr shadow, +4 fence) is at scratch +0x800. Its attach programs CP_RB_BASE,
  // CP_RB_CNTL (rptr write-back on), CP_RB_RPTR_ADDR, WPTR 0 and CP_SCRATCH(2). Packets are staged and each submit() is one
  // gRing.submit, fenced with CP_EVENT_WRITE CACHE_FLUSH_TS | IRQ, then gRing.wait on that fence
  const bool viaRing = gLevel >= 6;
  if (viaRing) {
    gRingGpu = gpu;
    static const NativeAdrenoRingIo rio { nullptr, ringWrite, ringRead, ringBarrier, nullptr, nullptr };
    static const NativeAdrenoRingCache rcache { nullptr, ringPublish, ringAcquire };
    gRing.useA6xxFence ();
    const IOReturn attached = gRing.attach (&rio, &rcache, ringCpu, ringBytes, ringVa, fenceCpu, fenceBytes, fenceVa);
    IOLog ("s9gpu: G3: NativeAdrenoRing attach %#x (a6xx %d): rb base %#x%08x cntl %#x rptr addr %#x%08x\n", attached, gRing.a6xx (),
           r (0x801), r (0x800), r (0x802), r (0x805), r (0x804));
    if (attached) { gpuMap->release (); return; }
  } else {
    w64 (0x800, ringVa);                                               // CP_RB_BASE
    w (0x802, 10U | (2U << 8) | (1U << 27));                           // CP_RB_CNTL: 8 KiB, 32-byte blocks, no rptr write-back
  }
  IOLog ("s9gpu: G2: rb base %#x%08x cntl %#x, SQE base %#x%08x; RBBM status %#x\n", r (0x801), r (0x800), r (0x802), r (0x831),
         r (0x830), r (0x210));

  static uint32_t stage[64];
  uint32_t *ring = viaRing ? stage : reinterpret_cast<uint32_t *> (ringCpu);
  volatile uint32_t *scratch = reinterpret_cast<volatile uint32_t *> (scratchCpu);
  uint32_t wptr = 0;
  auto submit = [&] (const char *what) {
    if (viaRing) {
      uint32_t fence = 0, seen = 0;
      const IOReturn s = gRing.submit (stage, wptr, &fence);
      const NativeAdrenoRingClock clock { nullptr, ringNow, ringIdle };
      const NativeAdrenoRingFence f = s ? NativeAdrenoRingFenceArgument : gRing.wait (fence, &clock, 100000, &seen);
      IOLog ("s9gpu: G3: %s: %u words, submit %#x fence %u, wait %d (seen %u); rptr %#x wptr %#x shadow %#x; RBBM status %#x int0 %#x; "
             "CP hw fault %#x int %#x; cb1 fsr %#x far %#x%08x\n", what, wptr, s, fence, int (f), seen, r (0x806), r (0x807),
             reinterpret_cast<volatile uint32_t *> (fenceCpu)[0], r (0x210), r (0x201), r (0x821), r (0x823), rd (cb, 0x58),
             rd (cb, 0x64), rd (cb, 0x60));
      wptr = 0;
      return !s && f == NativeAdrenoRingFenceComplete;
    }
    cleanRange (ringCpu, ringBytes);
    w (0x807, wptr);                                                   // CP_RB_WPTR
    unsigned us = 0;
    for (; us < 100000; us += 50) {
      if (r (0x806) == wptr && !(r (0x210) & ~1u)) break;
      spinUs (50);
    }
    IOLog ("s9gpu: G2: %s: rptr %#x wptr %#x after %u us; RBBM status %#x int0 %#x; CP hw fault %#x int %#x; cb1 fsr %#x far %#x%08x\n",
           what, r (0x806), wptr, us, r (0x210), r (0x201), r (0x821), r (0x823), rd (cb, 0x58), rd (cb, 0x64), rd (cb, 0x60));
    return r (0x806) == wptr;
  };
  auto memWrite = [&] (unsigned slot, uint32_t value) {
    ring[wptr++] = pkt7 (0x3d, 3);                                     // CP_MEM_WRITE
    ring[wptr++] = uint32_t (scratchVa + 4 * slot); ring[wptr++] = uint32_t ((scratchVa + 4 * slot) >> 32); ring[wptr++] = value;
  };

  phase ("G2: SQE start and CP_ME_INIT");
  w (0x808, 1);                                                        // CP_SQE_CNTL: start
  ring[wptr++] = pkt7 (0x48, 8);                                       // CP_ME_INIT (a6xx_cp_init)
  ring[wptr++] = 0x2f; ring[wptr++] = 3; ring[wptr++] = 0x20000000;
  for (unsigned i = 0; i < 5; i++) ring[wptr++] = 0;
  if (!submit ("CP_ME_INIT")) { gpuMap->release (); return; }

  phase ("G2: CP_MEM_WRITE, still secure");
  memWrite (0, 0xc0ffee01);
  submit ("CP_MEM_WRITE");
  cleanRange (scratchCpu, 64);
  IOLog ("s9gpu: G2: scratch[0] %#x (want 0xc0ffee01)\n", scratch[0]);
  // hw_init after the zap shader: CP_SET_SECURE_MODE 0, the supported way out of the GPU's reset (secure) mode
  unsigned zapLimit = 3;
  PE_parse_boot_argn ("s9gpuzap", &zapLimit, sizeof (zapLimit));
  const int zap = zapLoad (zapLimit);
  IOLog ("s9gpu: G2: zap shader: %d%s\n", zap, zap ? "" : " (TrustZone authenticated it)");
  // zap -26: stopped before auth_and_reset (s9gpuzap=2), to see whether the freeze m4-gpu42 found after it needs the auth
  if (!zap || zap == -26) {
    // After the zap load: a CP_MEM_WRITE still in secure mode, then CP_SET_SECURE_MODE 0 alone, then a non-secure CP_MEM_WRITE
    // m4-gpu39..43 seemed to hang after auth_and_reset, but the log had lost those lines (see s9gpustop). m4-gpu44: GCC, GPUCC, the
    // GMU and RBBM all answer after the zap, two seconds on. Kept as a check with s9gpuverbose=1
    unsigned verbose = 0;
    PE_parse_boot_argn ("s9gpuverbose", &verbose, sizeof (verbose));
    if (verbose) {
      IOMemoryMap *ccMap, *gmuMap;
      const uintptr_t cc = mapPhys (0x5090000, 0x9000, &ccMap), gm = mapPhys (0x506a000, 0x30000, &gmuMap);
      for (unsigned t = 1; t <= 20; t++) {
        spinUs (100000);
        IOLog ("s9gpu: G2: %u ms after the zap, no register touched\n", t * 100);
        native_s9_ufs_log_flush ();
      }
      // The GPU's GCC branches (bit 31 CLK_OFF), turned back on if TZ left any off
      {
        IOMemoryMap *gccMap;
        const uintptr_t gcc = mapPhys (0x100000, 0x1f0000, &gccMap);
        phase ("G2: after the zap: GCC read");
        static const struct { const char *name; uint32_t off; } br[] = {
          { "cfg_ahb", 0x71004 }, { "memnoc_gfx", 0x7100c }, { "snoc_dvm_gfx", 0x71018 }, { "ddrss_gpu_axi", 0x44038 } };
        for (auto &b : br) {
          const uint32_t v = gcc ? rd (gcc, b.off) : 0;
          IOLog ("s9gpu: G2: after the zap: gcc %s cbcr %#x (%s)\n", b.name, v, (v & 0x80000000u) ? "off" : "on");
          if (gcc && (v & 0x80000000u)) {
            wr (gcc, b.off, v | 1);
            for (unsigned t = 0; t < 200 && (rd (gcc, b.off) & 0x80000000u); t++) spinUs (10);
            IOLog ("s9gpu: G2: gcc %s turned back on: cbcr %#x\n", b.name, rd (gcc, b.off));
          }
        }
        IOLog ("s9gpu: G2: gcc GPLL0 votes %#x\n", gcc ? rd (gcc, 0x52004) : 0);
        native_s9_ufs_log_flush ();
        if (gccMap) gccMap->release ();
      }
      phase ("G2: after the zap: GPUCC read");
      IOLog ("s9gpu: G2: after the zap: GX GDSC %#x CX GDSC %#x\n", cc ? rd (cc, 0x100c) : 0, cc ? rd (cc, 0x106c) : 0);
      phase ("G2: after the zap: GMU read");
      IOLog ("s9gpu: G2: after the zap: GMU RPMh power state %#x, GMU2HOST info %#x, SPTPRAC %#x, AHB fence status %#x\n",
             gm ? rd (gm, 0x50ec << 2) : 0, gm ? rd (gm, 0x5192 << 2) : 0, gm ? rd (gm, 0x50d0 << 2) : 0, gm ? rd (gm, 0x9313 << 2) : 0);
      phase ("G2: after the zap: RBBM read");
      IOLog ("s9gpu: G2: after the zap: RBBM status %#x, CP rptr %#x\n", r (0x210), r (0x806));
      if (ccMap) ccMap->release ();
      if (gmuMap) gmuMap->release ();
    }
    phase ("G2: CP_MEM_WRITE after the zap load");
    memWrite (3, 0xc0ffee04);
    submit ("CP_MEM_WRITE after the zap load");
    cleanRange (scratchCpu, 64);
    IOLog ("s9gpu: G2: scratch[3] %#x (want 0xc0ffee04)\n", scratch[3]);
    unsigned secure = 1;
    PE_parse_boot_argn ("s9gpusecure", &secure, sizeof (secure));
    if (!secure || zap) { gpuMap->release (); return; }
    phase ("G2: CP_SET_SECURE_MODE 0 alone");
    ring[wptr++] = pkt7 (0x66, 1); ring[wptr++] = 0;                     // CP_SET_SECURE_MODE
    if (viaRing) submit ("CP_SET_SECURE_MODE 0"); else {
    cleanRange (ringCpu, ringBytes);
    w (0x807, wptr);
    phase ("G2: CP_SET_SECURE_MODE written; first rptr read");
    for (unsigned t = 0; t < 8; t++) {
      spinUs (t ? 20000 : 1000);
      const uint32_t rp = r (0x806);
      IOLog ("s9gpu: G2: after %u ms: rptr %#x wptr %#x\n", t ? 1 + 20 * t : 1, rp, wptr);
      native_s9_ufs_log_flush ();
      if (rp == wptr) break;
    }
    }
    phase ("G2: status after CP_SET_SECURE_MODE");
    IOLog ("s9gpu: G2: RBBM status %#x int0 %#x; CP hw fault %#x int %#x; cb1 fsr %#x\n", r (0x210), r (0x201), r (0x821), r (0x823),
           rd (cb, 0x58));
    phase ("G2: CP_MEM_WRITE, non-secure");
    memWrite (2, 0xc0ffee03);
    submit ("CP_MEM_WRITE, non-secure");
    cleanRange (scratchCpu, 64);
    IOLog ("s9gpu: G2: scratch[2] %#x (want 0xc0ffee03): %s\n", scratch[2], scratch[2] == 0xc0ffee03 ? "the CP left secure mode" : "no");
    if (intMaskOn) {
      // The GPU interrupt, polled: a6xx_submit's fence, CP_EVENT_WRITE (0x46) CACHE_FLUSH_TS (4) | IRQ (bit 31) to scratch[4]. It should
      // raise RBBM_INT_0_STATUS bit 20 and assert SPI 300 (INTID 332: GICD_ISPENDR word 10, bit 12) until RBBM_INT_CLEAR_CMD.
      // The GIC is only read: XNU has not enabled 332, so nothing takes it
      phase ("G2: the GPU interrupt (CACHE_FLUSH_TS)");
      IOMemoryMap *gicMap = nullptr;
      const uintptr_t gicd = mapPhys (0x17a00000, 0x10000, &gicMap);
      auto gic = [gicd] (unsigned reg) { return gicd ? (rd (gicd, reg + 4 * 10) >> 12) & 1 : 2u; };   // 2: no mapping
      w (0x37, 0xffffffff);
      IOLog ("s9gpu: G2: irq before: status %#x; gic 332 pending %u active %u enabled %u\n", r (0x201), gic (0x200), gic (0x300),
             gic (0x100));
      ring[wptr++] = pkt7 (0x46, 4);
      ring[wptr++] = 4U | (1U << 31); ring[wptr++] = uint32_t (scratchVa + 16); ring[wptr++] = uint32_t ((scratchVa + 16) >> 32);
      ring[wptr++] = 0x5eed0001;
      submit ("CP_EVENT_WRITE CACHE_FLUSH_TS | IRQ");
      unsigned us = 0;
      for (; us < 10000 && !(r (0x201) & (1U << 20)); us += 10) spinUs (10);
      const uint32_t status = r (0x201);
      const unsigned pend = gic (0x200);
      cleanRange (scratchCpu, 64);
      IOLog ("s9gpu: G2: irq: status %#x after %u us (CACHE_FLUSH_TS %s); gic 332 pending %u; fence scratch[4] %#x (want 0x5eed0001)\n",
             status, us, (status & (1U << 20)) ? "set" : "not set", pend, scratch[4]);
      w (0x37, status);                                                // RBBM_INT_CLEAR_CMD, as a6xx_irq
      spinUs (10);
      IOLog ("s9gpu: G2: irq cleared: status %#x; gic 332 pending %u: %s\n", r (0x201), gic (0x200),
             (status & (1U << 20)) && pend == 1 && gic (0x200) == 0 ? "SPI 300 follows the GPU's interrupt" : "check");
      if (gicMap) gicMap->release ();
    }
    // A published accelerator keeps using the registers (its ring, timer and interrupt), so their mapping stays
    if (viaContext && scratch[2] == 0xc0ffee03 && gpuPublish ()) return;
  }
  // m4-gpu34: writing SECVID_TRUST_CNTL (Linux's fallback without a zap shader) hung the phone; TZ guards it. Only with s9gpusecvid=1
  unsigned secvid = 0;
  PE_parse_boot_argn ("s9gpusecvid", &secvid, sizeof (secvid));
  if (!secvid) { gpuMap->release (); return; }
  phase ("G2: SECVID_TRUST_CNTL 0, then CP_MEM_WRITE");
  w (0xf400, 0);
  memWrite (1, 0xc0ffee02);
  submit ("CP_MEM_WRITE after SECVID_TRUST_CNTL");
  cleanRange (scratchCpu, 64);
  IOLog ("s9gpu: G2: scratch[1] %#x (want 0xc0ffee02); SECVID_TRUST_CNTL reads %#x\n", scratch[1], r (0xf400));
  gpuMap->release ();
  // The buffer stays allocated: the CP may still fetch from it
}

// The GPU restart after a hang (G4, m4-gpu89/90: a compute job hung the A630 and nothing restarted it). NativeAdrenoSubmit::recover
// calls it from the driver's hangcheck (every 500 ms, under the publish lock), then retires the hung job as failed and replays the
// others. It is a6xx_recover for a GPU whose GMU it does not power-cycle, as sheng's gpuRestart: the SQE halted (CP_SQE_CNTL 3), the
// A630's VBIF drained (a6xx_bus_clear_pending_transactions without a GBIF), RBBM_SW_RESET_CMD held for 100 us, a630HwInit again, the
// ring programmed again (NativeAdrenoRing::restart), the SQE started, then hw_init's CP_ME_INIT and CP_SET_SECURE_MODE 0 (the zap
// shader stays loaded, as a6xx_zap_shader_init's "loaded"), unfenced so the replay keeps its fence numbers, and the CP waited idle.
// The GMU keeps running with its OOB vote. On success the probe's first-error state is cleared and the GPU is no longer marked
// stopped, so the display waits for its fences again and the next hang is caught. s9gpurecover=0 leaves the hook out.
// [0] restarts, [1] the step a failed one stopped at, [2] its status, [3] RBBM_STATUS after the reset, [4] VBIF_XIN_HALT_CTRL1,
// [5] RBBM_STATUS after the CP init, [6] the completed fence it restarted at
extern "C" { volatile uint32_t native_gpu_restart[8]; }
IOReturn gpuRestart (void *, NativeAdrenoRing *ring, uint32_t completed)
{
  volatile uint32_t *r = native_gpu_restart;
  r[0] = r[0] + 1; r[6] = completed;
  auto fail = [&] (uint32_t step, IOReturn status) { r[1] = step; r[2] = uint32_t (status); return status ? status : kIOReturnIOError; };
  const uintptr_t gpu = gRingGpu;
  if (!ring || !gpu || !gSqeVa) return fail (1, kIOReturnBadArgument);
  // The hang's own state, before the reset clears it (m4-gpu105..108: the counters' windows straddled the restart): the counters since the
  // last 10 s line ("perf ... 9000+n s"), the same 200 ms later ("9100+n": does anything still move?), and the debug bus. No log flush
  // here (the driver's hangcheck); the monitor flushes
  if (gPerfOn) { perfLog (9000 + r[0], false); IODelay (200000); perfLog (9100 + r[0], false); dbgbusDump ("hung", false); }
  auto rg = [gpu] (unsigned d) { return rd (gpu, d << 2); };
  auto wg = [gpu] (unsigned d, uint32_t v) { wr (gpu, d << 2, v); };
  wg (0x808, 3);                                                       // CP_SQE_CNTL: halt the SQE
  wg (0x3080, 0xf);                                                    // VBIF_XIN_HALT_CTRL0
  uint32_t ack = 0;
  for (unsigned i = 0; i < 20000 && (ack & 0xf) != 0xf; i++) ack = rg (0x3081);
  r[4] = ack;
  wg (0x3080, 0);
  wg (0x43, 1); (void) rg (0x43);                                      // RBBM_SW_RESET_CMD
  IODelay (100);
  wg (0x43, 0); (void) rg (0x43);
  r[3] = rg (0x210);
  gCpErr[0] = 0;                                                       // before hw_init unmasks CP_HW_ERROR and HANG_DETECT again
  a630HwInit (gpu, gGmuCp, gSqeVa);
  IOReturn status = ring->restart (completed);
  if (status) return fail (3, status);
  wg (0x808, 1);                                                       // CP_SQE_CNTL: start
  uint32_t words[11] = { pkt7 (0x48, 8), 0x2f, 3, 0x20000000, 0, 0, 0, 0, 0,   // CP_ME_INIT (a6xx_cp_init)
                         pkt7 (0x66, 1), 0 };                                  // CP_SET_SECURE_MODE 0
  status = ring->submitUnfenced (words, 11);
  if (status) return fail (4, status);
  const NativeAdrenoRingClock clock { nullptr, ringNow, ringIdle };
  status = ring->idle (&clock, 1000000);
  r[5] = rg (0x210);
  if (status) return fail (5, status);
  native_adreno_gpu_stopped = 0;
  if (gPerfOn) perfProgram ();                                         // the reset cleared the selects
  return kIOReturnSuccess;
}

void smmuFaults (uintptr_t smmu, const char *when)
{
  const uintptr_t cb = smmu + 0x8000;
  IOLog ("s9gpu: G1b: %s: cb0 fsr %#x far %#x%08x fsynr0 %#x fsynr1 %#x; sGFSR %#x sGFSYNR0 %#x\n", when, rd (cb, 0x58), rd (cb, 0x64),
         rd (cb, 0x60), rd (cb, 0x68), rd (cb, 0x6c), rd (smmu, 0x400), rd (smmu, 0x410));
}

// ---- G1c: Linux's legacy path after a6xx_gmu_start: a6xx_gmu_gfx_rail_on, a6xx_sptprac_enable, a6xx_gmu_hfi_start, a6xx_hfi_start_v1 ----

// A vote for an RPMh level (a6xx_gmu_rpmh_arc_votes_init): the primary arc's first level at or above it, and mx's
uint32_t arcVote (unsigned primary, unsigned level)
{
  if (!level) return 0;
  unsigned p = 0, sidx = 0, j;
  for (j = 0; j < gArcCount[primary]; j++)
    if (gArc[primary][j] >= level) { p = j; break; }
  if (j == gArcCount[primary]) return 0xffffffffu;
  for (j = 0; j < gArcCount[1]; j++) {
    if (gArc[1][j] >= level) { sidx = j; break; }
    if (gArc[1][j]) sidx = j;
  }
  return (uint32_t (gArc[primary][p]) << 16) | (sidx << 8) | p;
}

uint32_t gInit[5] = { 0, 0, kGmuIova + kDebugOff, 0x4000, 1 };   // INIT: seg id, debug buffer, its size, cold boot

struct Hfi {
  uintptr_t gmu;
  uint8_t *buf;     // the GMU buffer, write-combined
  uint32_t seq;
  uint32_t *table () { return reinterpret_cast<uint32_t *> (buf + kHfiOff); }
  uint32_t *header (unsigned q) { return table () + gQhdr + 12 * q; }
  uint32_t *queue (unsigned q) { return reinterpret_cast<uint32_t *> (buf + kHfiOff + 0x1000 * (q + 1)); }
  uint32_t g (unsigned d) { return rd (gmu, d << 2); }
  void gw (unsigned d, uint32_t v) { wr (gmu, d << 2, v); }
  void dump (const char *why)
  {
    uint32_t *c = header (0), *r = header (1), *rq = queue (1), *cq = queue (0);
    IOLog ("s9gpu: G1c: HFI %s: cmd status %u r %u w %u size %u; resp status %u r %u w %u; intr info %#x mask %#x; "
           "ctrl status %#x; cmd rx_request %#x\n", why, c[0], c[10], c[11], c[3], r[0], r[10], r[11], g (0x5192), g (0x5193), g (0x5180), c[8]);
    IOLog ("s9gpu: G1c: HFI: table %#x %#x %#x %#x %#x %#x; cmd[0..4] %#x %#x %#x %#x %#x; resp[0..3] %#x %#x %#x %#x\n",
           table ()[0], table ()[1], table ()[2], table ()[3], table ()[4], table ()[5], cq[0], cq[1], cq[2], cq[3], cq[4], rq[0], rq[1],
           rq[2], rq[3]);
  }
  // a6xx_hfi_send_msg + a6xx_hfi_wait_for_ack, legacy (no 4-dword alignment): 0, or why not
  const char *put (unsigned id, uint32_t *msg, unsigned dwords)
  {
    seq = (seq + 1) % 0xfff;
    msg[0] = (seq << 20) | (0u << 16) | (dwords << 8) | id;
    uint32_t *h = header (0), *q = queue (0);
    uint32_t w = h[11];
    const uint32_t size = h[3], space = (h[10] - w - 1 + size) % size;
    if (space < dwords) return "no room in the command queue";
    for (unsigned i = 0; i < dwords; i++) { q[w] = msg[i]; w = (w + 1) % size; }
    __asm__ volatile ("dsb sy" ::: "memory");
    h[11] = w;
    __asm__ volatile ("dsb sy" ::: "memory");
    gmuSync (buf);
    return nullptr;
  }
  // queued: the message is already in the queue (put), so only ring
  const char *send (unsigned id, uint32_t *msg, unsigned dwords, uint32_t *out, unsigned outDwords, bool queued = false)
  {
    if (!queued)
      if (const char *why = put (id, msg, dwords)) return why;
    gw (0x5194, 1);                                  // HOST2GMU_INTR_SET
    unsigned us = 0;
    // m4-gpu14: INIT had no answer in Linux's 5 ms; wait up to 200 ms and say how long it took
    for (; us < 200000 && !(g (0x5192) & 1); us += 100) spinUs (100);   // GMU2HOST_INTR_INFO.MSGQ
    gmuSync (buf);
    if (!(g (0x5192) & 1)) {
      dump ("no answer");
      return "no answer";
    }
    if (us > 5000) IOLog ("s9gpu: G1c: HFI: id %u answered after %u us\n", id, us);
    gw (0x5191, 1);                                  // GMU2HOST_INTR_CLR
    uint32_t *rh = header (1), *rq = queue (1);
    for (unsigned tries = 0; tries < 8; tries++) {
      uint32_t r = rh[10];
      if (r == rh[11]) return "response queue empty";
      uint32_t resp[19] = {};
      const uint32_t first = rq[r], n = (first >> 8) & 0xff;
      if (n > 19) return "response too long";
      for (unsigned i = 0; i < n; i++) { resp[i] = rq[r]; r = (r + 1) % rh[3]; }
      rh[10] = r;
      gmuSync (buf);
      if ((resp[0] & 0xff) == 100) {                 // F2H error
        IOLog ("s9gpu: G1c: HFI: firmware error %u\n", resp[1]);
        continue;
      }
      if (((resp[1] >> 20) & 0xfff) != seq) {
        IOLog ("s9gpu: G1c: HFI: unexpected seq %u (want %u)\n", (resp[1] >> 20) & 0xfff, seq);
        continue;
      }
      if (resp[2]) return "the firmware returned an error";
      for (unsigned i = 0; i < outDwords && i < 16; i++) out[i] = resp[3 + i];
      return nullptr;
    }
    return "no matching response";
  }
};

// Returns true when GX is on and held (GPU_SET), so the caller may read the GPU's registers
bool gmuBoot (uintptr_t gmu, uint8_t *buf)
{
  Hfi hfi { gmu, buf, 0 };
  auto g = [gmu] (unsigned d) { return rd (gmu, d << 2); };
  auto gw = [gmu] (unsigned d, uint32_t v) { wr (gmu, d << 2, v); };
  // m4-gpu25: an HFI doorbell or OOB with the firmware's power-state stack (DTCM 0x40038; nodes from 0x41254, 0x1c bytes, back
  // link at +0x10) empty trips its assert at 0x1944. Where does it empty? DTCM 0x40000 is host dword 0x1c00
  auto st = [&] (const char *when) {
    const uint32_t top = g (0x1c00 + 0x38 / 4);
    IOLog ("s9gpu: G1c: state stack %s: top %x (state %x flags %x back %x); 0x4002c %x\n", when, top,
           top >= 0x40000 && top < 0x44000 ? g (0x1c00 + (top - 0x40000) / 4) : 0,
           top >= 0x40000 && top < 0x44000 ? g (0x1c00 + (top + 4 - 0x40000) / 4) : 0,
           top >= 0x40000 && top < 0x44000 ? g (0x1c00 + (top + 0x10 - 0x40000) / 4) : 0, g (0x1c00 + 0x2c / 4));
  };
  st ("at boot");
  // The GPU's levels (mainline sdm845.dtsi gpu_opp_table) and the GMU's, with Linux's leading "off" level
  static const uint32_t gpuMhz[8] = { 0, 257, 342, 414, 520, 596, 675, 710 }, gpuLevel[8] = { 0, 64, 128, 192, 256, 320, 384, 416 };
  static const uint32_t gmuMhz[3] = { 0, 200, 400 }, gmuLevel[3] = { 0, 48, 128 };
  uint32_t gx[8], cx[3];
  for (unsigned i = 0; i < 8; i++) gx[i] = arcVote (0, gpuLevel[i]);
  for (unsigned i = 0; i < 3; i++) cx[i] = arcVote (2, gmuLevel[i]);
  IOLog ("s9gpu: G1c: gx votes %#x %#x %#x %#x %#x %#x %#x %#x; cx votes %#x %#x %#x\n", gx[0], gx[1], gx[2], gx[3], gx[4], gx[5],
         gx[6], gx[7], cx[0], cx[1], cx[2]);
  for (uint32_t v : gx) if (v == 0xffffffffu) { IOLog ("s9gpu: G1c: a GPU level isn't in cmd-db's gfx.lvl\n"); return false; }
  for (uint32_t v : cx) if (v == 0xffffffffu) { IOLog ("s9gpu: G1c: a GMU level isn't in cmd-db's cx.lvl\n"); return false; }

  phase ("GX rail on (boot OOB)");
  gw (0x23f8, 0);                          // BOOT_SLUMBER_OPTION: boot
  gw (0x23f9, gx[7] & 0xff);               // GX_VOTE_IDX: the highest level
  gw (0x23fa, (gx[7] >> 8) & 0xff);        // MX_VOTE_IDX
  gw (0x5194, 1u << 22);                   // OOB BOOT_SLUMBER set
  unsigned us = 0;
  for (; us < 10000 && !(g (0x5192) & (1u << 30)); us += 100) spinUs (100);
  const uint32_t info = g (0x5192);
  gw (0x5191, 1u << 30);
  IOLog ("s9gpu: G1c: boot OOB %s after %u us (intr info %#x); RPMh power state %#x\n", (info & (1u << 30)) ? "acked" : "not acked", us,
         info, g (0x50ec));
  st ("after the boot OOB");
  if (!(info & (1u << 30))) return false;

  phase ("SPTPRAC on");
  gw (0x81, 0x778000);                     // GX_SPTPRAC_POWER_CONTROL
  for (us = 0; us < 1000 && (g (0x50d0) & 0x38) != 0x28; us += 10) spinUs (10);
  IOLog ("s9gpu: G1c: SPTPRAC status %#x (%s)\n", g (0x50d0), (g (0x50d0) & 0x38) == 0x28 ? "on" : "not on");

  // m4-gpu27: the doorbell was taken (INFO_0 clear) but the command queue's read index stayed 0. The firmware's reader (0x24f8)
  // writes rx_request (qhdr +0x20) to 0 or 1 whenever it runs, so a sentinel there says whether it ran; s9gpuprefill=1 queues INIT
  // before HFI_CTRL_INIT, in case the GMU keeps a stale copy of the header from its start
  uint32_t *init = gInit;
  unsigned prefill = 0;
  PE_parse_boot_argn ("s9gpuprefill", &prefill, sizeof (prefill));
  if (prefill == 2) hfi.seq = 1;           // INIT went in before the CM3 started (gmuFirmware)
  else { hfi.header (0)[8] = 0x55; gmuSync (buf); }
  if (prefill == 1) { const char *why = hfi.put (0, init, 5); IOLog ("s9gpu: G1c: INIT queued before HFI start: %s\n", why ? why : "ok"); }
  __asm__ volatile ("dsb sy" ::: "memory");
  phase ("HFI start");
  gw (0x5186, 1);                          // HFI_CTRL_INIT
  for (us = 0; us < 10000 && !(g (0x5180) & 1); us += 100) spinUs (100);
  IOLog ("s9gpu: G1c: HFI ctrl status %#x after %u us\n", g (0x5180), us);
  st ("after HFI start");
  if (!(g (0x5180) & 1)) return false;

  phase ("HFI v1 messages");
  const char *why;
  gmuSync (buf);
  IOLog ("s9gpu: G1c: cmd rx_request after HFI start %#x (0x55: the reader hasn't run)\n", hfi.header (0)[8]);
  if ((why = hfi.send (0, init, 5, nullptr, 0, prefill != 0))) {
    IOLog ("s9gpu: G1c: INIT: %s\n", why);
    // m4-gpu15/16: the GMU never read the queue and wrote nothing to its memory. Is it alive (busy in its HFI handler on a stalled
    // memory read), or idle and ignoring the message? An OOB is register-only: an idle GMU acks it.
    // m4-gpu26: the doorbell (bit 0) reaches IRQ 36 through EN_0, whose handler (0xe5c) runs the dispatcher 0x1e54; it reads queue 0
    // through the descriptor pointer at DTCM 0x400d8 (Linux's qhdr layout). Did it fault already, and what do those look like?
    {
      auto dt = [&] (uint32_t a) { return g (0x1c00 + (a - 0x40000) / 4); };
      IOLog ("s9gpu: G1c: before GPU_SET: crash magic %#x; qdesc %x %x; h2g raw %#x en %#x %#x %#x %#x info0 %#x info2 %#x\n",
             dt (0x41e00), dt (0x400d8), dt (0x400dc), g (0x5196), g (0x5197), g (0x5198), g (0x5199), g (0x519a), g (0x519b),
             g (0x519d));
      // The firmware's trace (0x1818): count at DTCM 0x42000, entries (arg << 8 | event) at 0x42004 + 4 * (n & 0x7f)
      const uint32_t n = dt (0x42000);
      IOLog ("s9gpu: G1c: trace count %u\n", n);
      for (uint32_t i = n > 48 ? n - 48 : 0; i < n; i += 8) {
        uint32_t e[8] = {};
        for (unsigned k = 0; k < 8; k++) e[k] = i + k < n ? dt (0x42004 + 4 * ((i + k) & 0x7f)) : 0;
        IOLog ("s9gpu: G1c: trace %u: %x %x %x %x %x %x %x %x\n", i, e[0], e[1], e[2], e[3], e[4], e[5], e[6], e[7]);
      }
      const uint32_t q = dt (0x400d8);
      if (q >= 0x40000 && q < 0x43fc0)
        IOLog ("s9gpu: G1c: qdesc0 at %x: %x %x %x %x %x %x %x %x %x %x %x %x\n", q, dt (q), dt (q + 4), dt (q + 8), dt (q + 12),
               dt (q + 16), dt (q + 20), dt (q + 24), dt (q + 28), dt (q + 32), dt (q + 36), dt (q + 40), dt (q + 44));
    }
    phase ("GPU_SET OOB after the failed INIT (is the GMU alive?)");
    gw (0x5194, 1u << 16);
    unsigned t = 0;
    for (; t < 10000 && !(g (0x5192) & (1u << 24)); t += 100) spinUs (100);
    IOLog ("s9gpu: G1c: GPU_SET after INIT %s (intr info %#x, %u us); CX busy %#x, AO host irq %#x, fw busy %#x\n",
           (g (0x5192) & (1u << 24)) ? "acked: the GMU is alive and ignored the message" : "not acked: the GMU is stuck",
           g (0x5192), t, g (0x930c), g (0x9305), g (0x501a));
    IOLog ("s9gpu: G1c: AHB fence ctrl %#x status %#x; NMI control/status %#x; RBBM unmasked %#x; CM3 sysreset %#x\n", g (0x9310),
           g (0x9313), g (0x23f0), g (0x9315), g (0x5000));
    // m4-gpu24: the counters stayed 0 because the firmware points NMI, HardFault, BusFault and UsageFault at 0xcd4, which saves a
    // crash record at DTCM 0x41e00 (magic 0xdead5aab): r4-r11, sp, EXC_RETURN, msp/psp/xpsr, the NVIC words, then a copy of the
    // SCB (0xe000ed00, 0x74 bytes) at 0x41ecc, and raises CM3_FAULT. DTCM 0x40000 is host dword 0x1c00
    auto dt = [&] (uint32_t a) { return g (0x1c00 + (a - 0x40000) / 4); };
    IOLog ("s9gpu: G1c: crash magic %#x r4-r11 %x %x %x %x %x %x %x %x sp %x excret %x msp %x psp %x xpsr %x\n", dt (0x41e00),
           dt (0x41e04), dt (0x41e08), dt (0x41e0c), dt (0x41e10), dt (0x41e14), dt (0x41e18), dt (0x41e1c), dt (0x41e20),
           dt (0x41e38), dt (0x41e40), dt (0x41e44), dt (0x41e48), dt (0x41e4c));
    IOLog ("s9gpu: G1c: nvic iser %x %x ispr %x %x iabr %x %x; icsr %x cfsr %x hfsr %x mmfar %x bfar %x\n", dt (0x41e60),
           dt (0x41e64), dt (0x41e70), dt (0x41e74), dt (0x41e80), dt (0x41e84), dt (0x41ecc + 4), dt (0x41ecc + 0x28),
           dt (0x41ecc + 0x2c), dt (0x41ecc + 0x34), dt (0x41ecc + 0x38));
    // The hardware-stacked frame: r0 r1 r2 r3 r12 lr pc xpsr, above the handler's push {r4, lr} (or on PSP)
    const uint32_t er = dt (0x41e40);
    uint32_t sp = (er & 4) ? dt (0x41e48) : dt (0x41e38) + 8;
    if (sp >= 0x40000 && sp < 0x43fe0) {
      IOLog ("s9gpu: G1c: frame at %x: r0 %x r1 %x r2 %x r3 %x r12 %x lr %x pc %x xpsr %x\n", sp, dt (sp), dt (sp + 4), dt (sp + 8),
             dt (sp + 12), dt (sp + 16), dt (sp + 20), dt (sp + 24), dt (sp + 28));
      for (uint32_t a = sp + 32; a < 0x43f80; a += 32)
        IOLog ("s9gpu: G1c: stack %x: %x %x %x %x %x %x %x %x\n", a, dt (a), dt (a + 4), dt (a + 8), dt (a + 12), dt (a + 16),
               dt (a + 20), dt (a + 24), dt (a + 28));
    }
    return false;
  }
  uint32_t fwv[2] = { 0, (1u << 28) | (1u << 19) | (1u << 17) }, version = 0;
  if ((why = hfi.send (1, fwv, 2, &version, 1))) { IOLog ("s9gpu: G1c: FW_VERSION: %s\n", why); return false; }
  IOLog ("s9gpu: G1c: INIT ok; firmware HFI version %#x\n", version);
  uint32_t perf[3 + 32 + 8] = {};
  perf[1] = 8; perf[2] = 3;
  for (unsigned i = 0; i < 8; i++) { perf[3 + 2 * i] = gx[i]; perf[4 + 2 * i] = gpuMhz[i] * 1000; }
  for (unsigned i = 0; i < 3; i++) { perf[35 + 2 * i] = cx[i]; perf[36 + 2 * i] = gmuMhz[i] * 1000; }
  if ((why = hfi.send (4, perf, 43, nullptr, 0))) { IOLog ("s9gpu: G1c: PERF_TABLE: %s\n", why); return false; }
  // a6xx_build_bw_table: one "off" level; the 630's GMU doesn't scale the bus. Layout: header, bw_level_num, cnoc_cmds_num,
  // ddr_cmds_num, cnoc_wait_bitmask, ddr_wait_bitmask, cnoc_cmds_addrs[6], cnoc_cmds_data[2][6], ddr_cmds_addrs[8], ddr_cmds_data[16][8]
  uint32_t bw[160] = {};
  bw[1] = 1; bw[2] = 3; bw[3] = 3; bw[4] = 0x05; bw[5] = 0x07;
  bw[6] = 0x50034; bw[7] = 0x5007c; bw[8] = 0x5004c;
  bw[12] = 0x40000000; bw[13] = 0; bw[14] = 0x40000000;
  bw[18] = 0x60000001; bw[19] = 0x20000001; bw[20] = 0x60000001;
  bw[24] = 0x50000; bw[25] = 0x5005c; bw[26] = 0x5000c;
  bw[32] = 0x40000000; bw[33] = 0x40000000; bw[34] = 0x40000000;
  // s9gpubw=1 (default): real DDR levels, as KGSL voted them through the A630's GMU (msm votes from the CPU's interconnect driver, which
  // this board lacks). sdm845's GPU OPP bandwidths (opp-peak-kBps), and for each of the three DDR BCMs above, found by address in
  // cmd-db, msm's GMU arithmetic (a6xx_gmu_rpmh_bw_votes_init): kbps x aux width / the node's bus width x 1000 / aux unit, clamped to
  // 1..0x3fff, as both x and y, with the valid bit. Bus widths are Linux's sdm845 nodes: MC0 (ebi) 4, SH0 (llcc) 16, ACV like ebi.
  // A BCM not found, or another name, keeps its "off" word at every level. s9gpubw=0: the single "off" level as before
  static const uint32_t bwKbps[] = { 0, 1648000, 2724000, 4068000, 6220000, 7216000 };
  unsigned bwOn = 1, sh0 = 0;
  PE_parse_boot_argn ("s9gpubw", &bwOn, sizeof (bwOn));
  // s9gpush0=1 (2026-12-17, gputime1): a fourth DDR command, cmd-db's SH0 (the memory NoC to the LLCC, qns_llcc), voted at the same
  // levels. The GPU's way to DDR is gpu -> mem_noc -> llcc -> ebi; the table above votes only the ebi end (MC0), and nothing on this
  // board votes SH0, so the NoC stays where the boot left it. gputime1 measured a Settings frame at ~54 ms of GPU busy, 77 % of it the
  // CP waiting for idle, UCHE busy 85 % and the SP mostly idle, the same at 270 or 710 MHz (scroll9): bandwidth that doesn't follow
  // either clock. Off by default until measured.
  PE_parse_boot_argn ("s9gpush0", &sh0, sizeof (sh0));
  gBwLevels = 0;
  if (bwOn && gBcmCount) {
    const unsigned levels = sizeof bwKbps / sizeof bwKbps[0];
    bw[1] = levels;
    if (sh0 == 1)
      for (unsigned k = 0; k < gBcmCount; k++)
        if (!strncmp (gBcm[k].id, "SH0", 4)) { bw[27] = gBcm[k].addr; bw[3] = 4; bw[5] = 0x0f; }
    if (sh0 == 1 && bw[3] != 4) IOLog ("s9gpu: G1c: BW: s9gpush0=1 but cmd-db has no SH0\n");
    for (unsigned j = 0; j < bw[3]; j++) {
      const Bcm *c = nullptr;
      for (unsigned k = 0; k < gBcmCount; k++) if (gBcm[k].addr == bw[24 + j]) c = &gBcm[k];
      const unsigned busWidth = !c ? 0 : !strncmp (c->id, "MC0", 4) ? 4 : !strncmp (c->id, "SH0", 4) ? 16 : !strncmp (c->id, "ACV", 4) ? 4 : 0;
      for (unsigned i = 0; i < levels; i++) {
        uint32_t v = 0x40000000;   // commit
        if (i && c && busWidth && c->unit && c->width) {
          uint64_t peak = uint64_t (bwKbps[i]) * c->width / busWidth;
          peak = peak * 1000 / c->unit;
          const uint32_t vote = peak > 0x3fff ? 0x3fff : peak ? uint32_t (peak) : 1;
          v |= 0x20000000 | vote << 14 | vote;
        }
        bw[32 + 8 * i + j] = v;
      }
      IOLog ("s9gpu: G1c: BW: DDR BCM %u at %#x: %s unit %u width %u vcd %u, bus width %u; votes %#x %#x %#x %#x %#x %#x\n", j, bw[24 + j],
             c ? c->id : "(not in cmd-db)", c ? c->unit : 0, c ? c->width : 0, c ? c->vcd : 0, busWidth, bw[32 + j], bw[40 + j], bw[48 + j],
             bw[56 + j], bw[64 + j], bw[72 + j]);
    }
    gBwLevels = levels;
  }
  if ((why = hfi.send (3, bw, 160, nullptr, 0))) { IOLog ("s9gpu: G1c: BW_TABLE: %s\n", why); return false; }
  uint32_t test[1] = {};
  why = hfi.send (5, test, 1, nullptr, 0);
  IOLog ("s9gpu: G1c: PERF_TABLE ok, BW_TABLE ok, TEST %s\n", why ? why : "ok");

  phase ("GPU_SET OOB");
  gw (0x5194, 1u << 30);                   // clear BOOT_SLUMBER (legacy: its clear bit is 30)
  gw (0x5194, 1u << 16);                   // OOB GPU_SET: keep the GPU on
  for (us = 0; us < 10000 && !(g (0x5192) & (1u << 24)); us += 100) spinUs (100);
  const uint32_t ack = g (0x5192);
  gw (0x5191, 1u << 24);
  IOLog ("s9gpu: G1c: GPU_SET %s after %u us (intr info %#x); RPMh power state %#x, SPTPRAC %#x\n",
         (ack & (1u << 24)) ? "acked" : "not acked", us, ack, g (0x50ec), g (0x50d0));
  if (!(ack & (1u << 24))) return false;
  // The GPU's clock: a6xx_gmu_set_freq's legacy path (the A630's GMU), which this board never ran, so the GX PLL stayed unlocked and the
  // GPU ran at about 9.7 MHz (m4-gpu109/110's counters). DCVS_ACK_OPTION 0, DCVS_PERF_SETTING (3 << 28) | the perf table's index, an
  // invalid bus index (0xff: the A630's GMU doesn't scale the bus), then OOB DCVS_SET (set bit 23, ack 31, clear 31) and DCVS_RETURN.
  // s9gpulevel=<1..7> picks the level (257 342 414 520 596 675 710 MHz; default 4, 520 MHz: there is no devfreq, so it stays there);
  // 0 leaves the clock alone
  unsigned level = 4;
  PE_parse_boot_argn ("s9gpulevel", &level, sizeof (level));
  if (level > 7) level = 7;
  if (level) {
    uint32_t bwIndex = 0, ret = 0;
    unsigned t = 0;
    const bool acked = dcvsVote (gmu, level, &bwIndex, &ret, &t);
    IOLog ("s9gpu: G1c: DCVS level %u (%u MHz), bus level %#x, %s after %u us, DCVS_RETURN %#x\n", level, kGpuMhz[level], bwIndex,
           acked ? "acked" : "not acked", t, ret);
    if (acked) gGpuLevel = level;
  }
  return true;
}

void gmuFirmware (void)
{
  const size_t fwBytes = size_t (s9_a630_gmu_end - s9_a630_gmu);
  if (!fwBytes || fwBytes > 0x8000 || (fwBytes & 3)) {
    IOLog ("s9gpu: G1b: no usable a630_gmu.bin built in (%zu bytes)\n", fwBytes);
    return;
  }
  IOMemoryMap *gmuMap, *smmuMap, *pdcMap, *seqMap;
  const uintptr_t gmu = mapPhys (0x506a000, 0x30000, &gmuMap), smmu = mapPhys (0x5040000, 0x10000, &smmuMap);
  const uintptr_t pdc = mapPhys (0xb280000, 0x10000, &pdcMap), seq = mapPhys (0xb480000, 0x10000, &seqMap);
  if (!gmu || !smmu || !pdc || !seq) {
    IOLog ("s9gpu: G1b: no mapping\n");
    return;
  }
  auto g = [gmu] (unsigned dword) { return rd (gmu, dword << 2); };
  auto gw = [gmu] (unsigned dword, uint32_t v) { wr (gmu, dword << 2, v); };
  const uintptr_t rscc = gmu + 0x23000;   // a630: the RSCC inside the GMU's window (Linux: gmu->mmio + 0x23000)
  auto rw = [rscc] (unsigned dword, uint32_t v) { wr (rscc, dword << 2, v); };
  auto pw = [pdc] (unsigned dword, uint32_t v) { wr (pdc, dword << 2, v); };

  phase ("SMMU for the GMU (stream 5)");
  IOBufferMemoryDescriptor *mem = nullptr;
  uint8_t *buf = gmuMemory (smmu, &mem);
  if (!buf) {
    IOLog ("s9gpu: G1b: no memory\n");
    return;
  }

  phase ("RSCC and PDC (a6xx_gmu_rpmh_init)");
  rw (0x4, 1U << 24);                      // RSC_STATUS0_DRV0: disable SDE clock gating
  rw (0xb, 1);                             // PDC_SLAVE_ID_DRV0
  rw (0xe, 0); rw (0xd, 0); rw (0xe + 2, 0); rw (0xd + 2, 0); rw (0xe + 4, 0x80000000u); rw (0xd + 4, 0);
  rw (0x100, 0); rw (0x8, 0x4520); rw (0x9, 0x4510); rw (0xa, 0x4514);
  const uint32_t rsccSeq[5] = { 0xa7a506a0, 0xa1e6a6e7, 0xa2e081e1, 0xe9a982e2, 0x0020e8a8 };
  for (unsigned i = 0; i < 5; i++) rw (0x180 + i, rsccSeq[i]);
  const uint32_t pdcSeq[5] = { 0xfebea1e1, 0xa5a4a3a2, 0x8382a6e0, 0xbce3e284, 0x002081fc };
  for (unsigned i = 0; i < 5; i++) wr (seq, i << 2, pdcSeq[i]);
  // Linux puts 0x30080 in the third command of each TCS for the A630; this phone's cmd-db has gfx.lvl elsewhere
  // m4-gpu13..18 used cmd-db's gfx.lvl (0x30050): the GMU then never served HFI, its RPMh power state read 0xf. Mainline Linux on this
  // phone (linux-s9plus, the GPU ran) uses its hard-coded 0x30080; s9gpugfxarc=1 goes back to cmd-db's value.
  unsigned useCmdDb = 0;
  PE_parse_boot_argn ("s9gpugfxarc", &useCmdDb, sizeof (useCmdDb));
  const uint32_t gfx = (useCmdDb && gGfxArc) ? gGfxArc : 0x30080;
  IOLog ("s9gpu: G1b: PDC gfx arc %#x (cmd-db %#x, Linux's A630 value 0x30080)\n", gfx, gGfxArc);
  pw (0x1573, 7); pw (0x1574, 0); pw (0x1572, 0);
  pw (0x1575, 0x10108); pw (0x1576, 0x30010); pw (0x1577, 1);
  pw (0x1579, 0x10108); pw (0x157a, 0x30000); pw (0x157b, 0);
  pw (0x157d, 0x10108); pw (0x157e, gfx); pw (0x157f, 0);
  pw (0x15d7, 7); pw (0x15d8, 0); pw (0x15d6, 0);
  pw (0x15d9, 0x10108); pw (0x15da, 0x30010); pw (0x15db, 2);
  pw (0x15dd, 0x10108); pw (0x15de, 0x30000); pw (0x15df, 3);
  pw (0x15e1, 0x10108); pw (0x15e2, gfx); pw (0x15e3, 3);
  pw (0x1148, 0); pw (0x1140, 0x80000001u);
  // a6xx_rpmh_stop, which rpmh_init ends with
  gw (0x9307, 1);
  bool stopped = false;
  for (unsigned us = 0; us < 10000 && !(stopped = rd (rscc, 0x4 << 2) & (1U << 16)); us += 100) spinUs (100);
  gw (0x9307, 0);
  IOLog ("s9gpu: G1b: RSC stop %s (status0 %#x)\n", stopped ? "ok" : "timed out", rd (rscc, 0x4 << 2));

  phase ("RPMh start (a6xx_rpmh_start)");
  gw (0x51cc, 1);                          // GMU_GENERAL_7: TCM retention
  gw (0x9307, 1U << 1);
  bool acked = false;
  for (unsigned us = 0; us < 10000 && !(acked = g (0x9308) & (1U << 1)); us += 100) spinUs (100);
  bool idle = false;
  for (unsigned us = 0; acked && us < 10000 && !(idle = !rd (rscc, 0x101 << 2)); us += 100) spinUs (100);
  gw (0x9307, 0);
  IOLog ("s9gpu: G1b: RSC wake: ack %s, sequencer %s (ack %#x, busy %#x)\n", acked ? "ok" : "timed out", idle ? "idle" : "busy",
         g (0x9308), rd (rscc, 0x101 << 2));
  if (!acked || !idle) {
    smmuFaults (smmu, "after RPMh");
    return;
  }

  phase ("firmware into the ITCM");
  const uint32_t *fw = reinterpret_cast<const uint32_t *> (s9_a630_gmu);
  for (size_t i = 0; i < fwBytes / 4; i++) gw (0xc00 + unsigned (i), fw[i]);
  unsigned bad = 0;
  for (size_t i = 0; i < fwBytes / 4; i++) bad += g (0xc00 + unsigned (i)) != fw[i];
  IOLog ("s9gpu: G1b: %zu bytes written, %u words read back different\n", fwBytes, bad);

  phase ("boot registers and CM3 release");
  gw (0x501c, 0);                          // CM3_FW_INIT_RESULT
  gw (0x5001, 0x02);                       // CM3_BOOT_CONFIG
  gw (0x5185, kGmuIova + kHfiOff);         // HFI_QTBL_ADDR
  gw (0x5184, 1);                          // HFI_QTBL_INFO
  gw (0x9311, (1U << 31) | (0xaU << 18) | 0xa0);   // AHB_FENCE_RANGE_0
  gw (0x502d, 0x4052);                     // CM3_CFG: no jump to the NMI handler
  gw (0x5182, 0x06030200);                 // HFI_SFR_ADDR: the chip id in the GMU's layout (630, patch 2: "qcom,adreno-630.2")
  gw (0x5100, (kGmuIova + kLogOff) | (0x4000 / 4096 - 1));   // PWR_COL_CP_MSG: the log
  gw (0x4c0f, 1); gw (0x4c00, 1); gw (0x4c01, 1);            // SYS_BUS, ICACHE, DCACHE config
  gw (0x50c0, 0x9c40400);                  // PWR_COL_INTER_FRAME_CTRL
  gw (0x50e8, g (0x50e8) | 1 | (1U << 4) | (1U << 8) | (1U << 9) | (1U << 10) | (1U << 11));   // RPMH_CTRL: the votes
  const uint32_t version = g (0x1c00 + 0xff8);
  const uint32_t mask = version <= 0x20010004 ? 0xffffffffu : 0x1ffu, want = version <= 0x20010004 ? 0xbabefaceu : 0x100u;
  IOLog ("s9gpu: G1b: SYS_BUS %#x ICACHE %#x DCACHE %#x config read back\n", g (0x4c0f), g (0x4c00), g (0x4c01));
  // m4-gpu30: the GMU reads the table (its queue pointer follows t[2]) but the reader saw an empty queue and its writes never landed,
  // as if it serves a line of the header cached when it started. s9gpuprefill=2 queues INIT before the CM3 runs at all
  unsigned prefill = 0;
  PE_parse_boot_argn ("s9gpuprefill", &prefill, sizeof (prefill));
  if (prefill == 2) {
    Hfi early { gmu, buf, 0 };
    early.header (0)[8] = 0x55;
    gmuSync (buf);
    const char *why = early.put (0, gInit, 5);
    IOLog ("s9gpu: G1b: INIT queued before the CM3 start: %s\n", why ? why : "ok");
  }
  gw (0x5000, 1);                          // CM3_SYSRESET
  gw (0x5101, 0);                          // PWR_COL_CP_RESP: the log's write index
  gw (0x5000, 0);
  uint32_t result = 0;
  unsigned us = 0;
  for (; us < 10000 && ((result = g (0x501c)) & mask) != want; us += 100) spinUs (100);
  IOLog ("s9gpu: G1b: firmware version %#x; init result %#x after %u us: %s\n", version, result, us,
         (result & mask) == want ? "the GMU is running" : "no answer");
  IOLog ("s9gpu: G1b: HFI ctrl status %#x, version %#x, AO host irq %#x, fw busy %#x\n", g (0x5180), g (0x5181), g (0x9305), g (0x501a));
  smmuFaults (smmu, "after the CM3 start");
  if ((result & mask) != want) return;
  const bool held = gmuBoot (gmu, buf);
  smmuFaults (smmu, "after G1c");
  // m4-gpu15: the GMU never read its command queue (read index 0) and nothing faulted. Does the table resolve, and did the GMU write
  // anything into its memory? ATS1PR (cb + 0x800) translates a VA as a privileged read; ATSR (0x8f0) bit 0 is active; PAR at 0x50.
  {
    const uintptr_t cb = smmu + 0x8000;
    phase ("SMMU translation check (ATS1PR)");
    wr (cb, 0x800, kGmuIova + kHfiOff); wr (cb, 0x804, 0);
    unsigned spins = 0;
    for (; spins < 100000 && (rd (cb, 0x8f0) & 1); spins++) {}
    IOLog ("s9gpu: G1c: ATS1PR %#x: atsr %#x, par %#x%08x (buffer at %#llx + %#x)\n", kGmuIova + kHfiOff, rd (cb, 0x8f0), rd (cb, 0x54),
           rd (cb, 0x50), (unsigned long long) gGmuPa, kHfiOff);
    static const struct { const char *name; uint32_t off, bytes; } areas[] = {
      { "dummy", 0, 0x1000 }, { "log", kLogOff, 0x4000 }, { "debug", kDebugOff, 0x4000 }, { "hfi past the queues", kHfiOff + 0x3000, 0x1000 } };
    gmuSync (buf);
    for (auto &area : areas) {
      const uint32_t *w = reinterpret_cast<const uint32_t *> (buf + area.off);
      unsigned nonzero = 0, first = ~0u;
      for (unsigned i = 0; i < area.bytes / 4; i++) if (w[i]) { nonzero++; if (first == ~0u) first = i; }
      IOLog ("s9gpu: G1c: %s: %u nonzero words%s", area.name, nonzero, nonzero ? ", from" : "\n");
      if (nonzero) IOLog (" +%#x: %#x %#x %#x %#x\n", first * 4, w[first], w[first + 1], w[first + 2], w[first + 3]);
    }
  }
  IOMemoryMap *ccMap;
  const uintptr_t cc = mapPhys (0x5090000, 0x9000, &ccMap);
  const uint32_t gxGdsc = cc ? rd (cc, 0x100c) : 0;
  if (ccMap) ccMap->release ();
  IOLog ("s9gpu: G1c: GX GDSC %#x (%s)\n", gxGdsc, (gxGdsc & 0x80000000u) ? "on" : "off");
  if (held && (gxGdsc & 0x80000000u)) {
    phase ("first GPU register reads (RBBM)");
    gpuStage ();
    if (gLevel >= 5) gpuCp (smmu);
  }
  // Left running: the next boot starts from UEFI's state. The buffer stays allocated (mem is not released) since the GMU uses it.
}

void probeMain (unsigned enabled);


}  // namespace

// M6 on iOS 27 (docs/ios26-27.md, "M6 status"): gpu-addon=2 shows the Metal plugin over /System/Library/Extensions once the Data
// volume is up. 21H461's addon mount (UniXNU's zzy-native-gpu-addon-mount.patch, gpu-addon=1) runs in launchd's exec after the
// kernel's own Data mount; on 24B156 launchd mounts Data from #30 (XNU_OWNER_DATA_MOUNT is off), so that code isn't built. This
// thread waits for the plugin's Info.plist under /private/var/ngpu/addons (put there over the shell), then makes the same mount:
// bindfs, read-only, union, so the sealed bundles stay visible beside ours. native_bindfs_boot_mount stands in for the bindfs
// entitlement, as around the original's mount() call. kernel_mount hands bindfs our source path as kernel memory, which its
// copyinstr reads from this kernel thread.
extern "C" volatile int native_bindfs_boot_mount;   // bind_vfsops.c (zzy-native-gpu-addon-mount.patch)
extern "C" int kernel_mount (const char *, vnode_t, vnode_t, const char *, void *, size_t, int, uint32_t, vfs_context_t);
extern "C" { volatile int native_s9_addon_late[4]; }   // [0] stage (1 waiting, 2 found, 3 mounted, 4 visible), [1] status, [2] ms waited
namespace {
// /System/Cryptexes/OS (2026-12-22): the System volume's entries for cryptex content are links there, by way of /private/preboot/Cryptexes/OS,
// which is empty here since the SystemOS cryptex is a union over "/". LaunchServices so has no record of WebKit's extensions (WebContent,
// Networking, GPU) and Safari loads no page. The same view as UniXNU's native_cryptex_os_view (zzyb-native-cryptex-os-view.patch), which isn't
// reached here: the folders under /private/var/ngpu/preboot over /private/preboot, then the cryptex's /System and /usr in them, read-only
// and not as unions, so a lookup stays on the cryptex. Without the folders nothing is mounted. s9cryptexview=0 turns it off.
// lsd must build its database after this: it doesn't look at system content again on the same iOS build.
void cryptexView (vfs_context_t ctx)
{
  static const char *const wanted[] = { "/private/var/ngpu/preboot/Cryptexes/OS/System", "/private/var/ngpu/preboot/Cryptexes/OS/usr" };
  static const struct { const char *source, *point; int flags; } mounts[] = {
    { "/private/var/ngpu/preboot", "/private/preboot", MNT_UNION },
    { "/System", "/private/preboot/Cryptexes/OS/System", 0 },
    { "/usr", "/private/preboot/Cryptexes/OS/usr", 0 } };
  unsigned on = 1;
  if (PE_parse_boot_argn ("s9cryptexview", &on, sizeof (on)) && !on) return;
  vnode_t vp = NULLVP;
  for (const char *path : wanted) {
    if (vnode_lookup (path, 0, &vp, ctx)) {
      IOLog ("s9gpu: cryptex view: no %s; not mounted\n", path);
      return;
    }
    vnode_put (vp);
  }
  int error = 0;
  unsigned done = 0;
  for (auto &m : mounts) {
    char source[64] = {};
    strlcpy (source, m.source, sizeof (source));
    native_bindfs_boot_mount = 1;
    error = kernel_mount ("bindfs", NULLVP, NULLVP, m.point, source, strlen (source) + 1, MNT_RDONLY | m.flags, 0x01, ctx);
    native_bindfs_boot_mount = 0;
    if (error) break;
    done++;
  }
  const int seen = vnode_lookup ("/System/Cryptexes/OS/System/Library/ExtensionKit/Extensions/WebContentExtension.appex/Info.plist", 0, &vp, ctx);
  if (!seen) vnode_put (vp);
  IOLog ("s9gpu: cryptex view: %u of 3 mounted, error %d; WebKit's extension through it: %d\n", done, error, seen);
}
// The audio plug-in (package/s9audio) beside Apple's, the same way: only with s9adsp=5 and only if it is there. audiomxd looks once, when it starts.
void audioPlugInView (vfs_context_t ctx)
{
  unsigned adsp = 0;
  if (!PE_parse_boot_argn ("s9adsp", &adsp, sizeof (adsp)) || adsp < 5) return;
  char source[] = "/private/var/ngpu/hal";
  vnode_t vp = NULLVP;
  if (vnode_lookup ("/private/var/ngpu/hal/S9Audio.driver/Info.plist", 0, &vp, ctx)) {
    IOLog ("s9gpu: audio plug-in: not installed\n");
    return;
  }
  vnode_put (vp);
  native_bindfs_boot_mount = 1;
  const int error = kernel_mount ("bindfs", NULLVP, NULLVP, "/System/Library/Audio/Plug-Ins/HAL", source, sizeof (source), MNT_RDONLY | MNT_UNION, 0x01, ctx);
  native_bindfs_boot_mount = 0;
  const int seen = vnode_lookup ("/System/Library/Audio/Plug-Ins/HAL/S9Audio.driver/Info.plist", 0, &vp, ctx);
  if (!seen) vnode_put (vp);
  IOLog ("s9gpu: audio plug-in: mounted %d, seen %d\n", error, seen);
}
void addonLateMount (void *, wait_result_t)
{
  static const char plist[] = "/private/var/ngpu/addons/NativeAdrenoMetal.bundle/Info.plist";
  static char source[] = "/private/var/ngpu/addons";
  native_s9_addon_late[0] = 1;
  vfs_context_t ctx = vfs_context_create (nullptr);
  vnode_t vp = NULLVP;
  unsigned waited = 0;
  // Data comes up in launchd's mount phase; backboardd opens Metal after that. 5 ms polls keep the window small.
  while (vnode_lookup (plist, 0, &vp, ctx)) {
    if (waited >= 300000) {
      native_s9_addon_late[1] = ENOENT;
      IOLog ("s9gpu: addon: no %s after %u s; no mount\n", plist, waited / 1000);
      vfs_context_rele (ctx);
      return;
    }
    IOSleep (5);
    waited += 5;
  }
  vnode_put (vp);
  native_s9_addon_late[0] = 2;
  native_s9_addon_late[2] = (int) waited;
  native_bindfs_boot_mount = 1;
  int error = kernel_mount ("bindfs", NULLVP, NULLVP, "/System/Library/Extensions", source, sizeof (source),
                            MNT_RDONLY | MNT_UNION, 0x01 /* KERNEL_MOUNT_NOAUTH */, ctx);
  native_bindfs_boot_mount = 0;
  native_s9_addon_late[1] = error;
  if (!error) {
    native_s9_addon_late[0] = 3;
    if (!vnode_lookup ("/System/Library/Extensions/NativeAdrenoMetal.bundle/Info.plist", 0, &vp, ctx)) {
      vnode_put (vp);
      native_s9_addon_late[0] = 4;
    }
  }
  IOLog ("s9gpu: addon: Info.plist after %u ms; bindfs over /System/Library/Extensions: %d, stage %d%s\n", waited, error,
         native_s9_addon_late[0], native_s9_addon_late[0] == 4 ? " (the plugin shows through)" : "");
  audioPlugInView (ctx);
  cryptexView (ctx);
  vfs_context_rele (ctx);
}
}  // namespace

extern "C" void native_s9_gpu_probe (void)
{
  unsigned enabled = 0;
  if (!PE_parse_boot_argn ("s9gpu", &enabled, sizeof (enabled)) || !enabled) return;
  static bool started;
  if (started) return;
  started = true;
  unsigned addon = 0;
  PE_parse_boot_argn ("gpu-addon", &addon, sizeof (addon));
  if (addon == 2) {
    thread_t th = nullptr;
    if (kernel_thread_start (addonLateMount, nullptr, &th) == KERN_SUCCESS) thread_deallocate (th);
  }
  // m4-gpu3..7: on a thread of its own the probe never got going (IOSleep and even a 10 s clock spin never finished: the
  // thread seems never to run again once it gives up the CPU). Called directly, after the UFS log thread has started.
  IOLog ("s9gpu: probe now (s9gpu=%u)\n", enabled);
  probeMain (enabled);
}

namespace {

void probeMain (unsigned enabled)
{
  bool ahbOn = false, busOn = false, cxOn = false, gxOn = false;
  if (enabled >= 3) {
    // Read first so the log has UEFI's state, then power up, then read again (level 4 keeps the log short: pmsg's ring is 64 KiB, and
    // m4-gpu23 filled it before the end)
    bool ignored;
    if (enabled == 3) gccStage (&ahbOn, &ignored);
    else ahbOn = true;
    if (ahbOn && enabled == 3) gpuccStage (&cxOn, &gxOn);
    if (!ahbOn || !powerUp ()) {
      IOLog ("s9gpu: done\n");
      return;
    }
    ahbOn = busOn = cxOn = gxOn = false;
  }
  gccStage (&ahbOn, &busOn);
  if (!ahbOn) {
    IOLog ("s9gpu: cfg_ahb off: GPUCC, GMU and GPU not read\n");
  } else {
    gpuccStage (&cxOn, &gxOn);
    if (!cxOn) {
      IOLog ("s9gpu: CX off: GMU, SMMU and GPU not read\n");
    } else {
      if (enabled == 3) gmuStage ();
      // m4-gpu2: with CX, memnoc_gfx, snoc_dvm_gfx and cfg_ahb all on, the first SMMU read never returned (nothing after the GMU
      // lines; boot stopped there). Only with s9gpusmmu=1.
      unsigned smmu = 0;
      PE_parse_boot_argn ("s9gpusmmu", &smmu, sizeof (smmu));
      if (busOn && smmu) {
        smmuStage ();
      } else {
        IOLog ("s9gpu: SMMU not read (memnoc_gfx %s, s9gpusmmu=%u)\n", busOn ? "on" : "off", smmu);
      }
      // The GPU core also needs its own clock, which the GMU runs on an A630 and GPUCC does not show: only with s9gpu=2
      if (gxOn && enabled == 2)
        gpuStage ();
      else
        IOLog ("s9gpu: GPU not read (GX %s, s9gpu=%u; the core is read only with 2)\n", gxOn ? "on" : "off", enabled);
    }
  }
  cmdDbStage ();
  gLevel = enabled;
  if (enabled >= 4 && cxOn && busOn) gmuFirmware ();
  IOLog ("s9gpu: done\n");
  // m4-gpu37..43 looked like hangs, but iOS booted on each time: the log keeps its first 16 KiB and rings the rest, and the boot's
  // later output overwrote the probe's last lines. From level 5, end the run a few seconds after the probe (s9gpustop=<s>, 0 = no)
  unsigned stop = enabled >= 5 ? 5 : 0;
  PE_parse_boot_argn ("s9gpustop", &stop, sizeof (stop));
  if (stop) native_wdog_stop_after (stop);
}

}  // namespace
