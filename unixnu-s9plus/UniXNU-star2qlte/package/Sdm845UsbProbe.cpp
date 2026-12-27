// SPDX-License-Identifier: BSD-2-Clause-Patent
// Sdm845UsbProbe: USB stage 0 (HANDOFF "USB to the Mac"). With s9usbprobe=1 it logs, read only, what
// UEFI's UsbStartDxe and Qualcomm's UsbConfigDxe left of the USB port after ExitBootServices, to decide
// how much of the SDM845 bring-up (stage 2) the QcomDwc3-style subclass of AppleUSBXDCI needs:
//
//   1. GCC: the USB30_PRIM GDSC and BCR, and every branch the controller and its PHYs use
//   2. the QUSB2 HS PHY (0x088e2000): PWR_CTRL1 (UsbStartDxe puts back its ReadyToBoot value, not
//      UsbConfigDxe's non-driving 0x23), the PLL status, the port tuning; the QMP v3 PHY's PCS status
//   3. DWC3 (0x0a600000, globals at +0xc100): GSNPSID, GCTL, GUSB2PHYCFG, GUSB3PIPECTL, the event
//      buffer (GEVNTADR/SIZ/COUNT), DCFG, DCTL (RUN_STOP: still running?), DEVTEN, DSTS, DALEPENA,
//      and the first words of UEFI's event buffer when the SMMU leaves addresses physical
//   4. QSCRATCH (0x0a6f8800): HS_PHY_CTRL, SS_PHY_CTRL (UsbStartDxe's VBUS override), the power events
//   5. the apps SMMU: the stream group matching SID 0x740 (UsbStartDxe widens the SD card's, SID 0xa0),
//      its S2CR and context bank
//
// s9usbprobe=2 adds stage 1's check: it loads com.apple.driver.AppleUSBXDCI (prelinked through board.toml's os_overrides) and
// compares its metaclass with scripts/usb-xdci-21H461.json: 0x2440 bytes, at the recorded address less the prelink slide.
//
// Then DSTS and GEVNTCOUNT four more times, a second apart: a host on the cable moving the link or
// filling the event buffer shows the controller still alive. Each block is read only when its power
// domain and clocks show on (an unclocked read can hang the bus). Lines start "s9usb:".
//
// Offsets: mainline gcc-sdm845.c, phy-qcom-qusb2.c (sdm845_regs_layout), phy-qcom-qmp-combo.c,
// dwc3/core.h, dwc3-qcom.c, the ARM SMMUv2 register map, and uefi-s9plus's UsbStartDxe.c.
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include <kern/clock.h>
#include <libkern/OSKextLib.h>
#include <kern/thread.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSSymbol.h>

extern "C" void native_s9_ufs_log_flush (void);   // Sdm845UfsProbe.cpp
extern "C" void native_s9_usb_probe (void);

namespace {

constexpr uint64_t kGcc = 0x00100000, kGccSize = 0x1f0000;
constexpr uint64_t kQusb2 = 0x088e2000, kQusb2Size = 0x400;
constexpr uint64_t kQmp = 0x088e8000, kQmpSize = 0x3000;
constexpr uint64_t kDwc3 = 0x0a600000, kDwc3Size = 0xd000;
constexpr uint64_t kQscratch = 0x0a6f8800, kQscratchSize = 0x400;
constexpr uint64_t kSmmu = 0x15000000, kSmmuSize = 0x80000;
constexpr uint32_t kUsbSid = 0x740;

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

bool clkOn (uint32_t cbcr) { return !(cbcr & 0x80000000u); }   // a branch's CBCR: bit 31 CLK_OFF

void spinMs (uint64_t ms)
{
  uint64_t start = mach_absolute_time (), span;
  nanoseconds_to_absolutetime (ms * NSEC_PER_MSEC, &span);
  while (mach_absolute_time () - start < span) __asm__ volatile ("yield");
}

// GCC, mainline gcc-sdm845.c
struct Branch { const char *name; unsigned at; };
const Branch kBranches[] = {
  { "usb30_prim_master", 0xf00c }, { "usb30_prim_sleep", 0xf010 }, { "usb30_prim_mock_utmi", 0xf014 },
  { "usb3_prim_phy_aux", 0xf04c }, { "usb3_prim_phy_com_aux", 0xf050 }, { "usb3_prim_phy_pipe", 0xf054 },
  { "cfg_noc_usb3_prim_axi", 0x502c }, { "aggre_usb3_prim_axi", 0x82018 }, { "usb_phy_cfg_ahb2phy", 0x6a004 },
  { "usb3_prim_clkref", 0x8c008 },
};

void logDwc3 (uintptr_t d, const char *when)
{
  const uint32_t dsts = rd (d, 0xc70c);
  IOLog ("s9usb: %s: dctl %#x dsts %#x (speed %u, linkstate %#x, devctrlhlt %u, rss %u) gevntcount %#x\n", when,
         rd (d, 0xc704), dsts, dsts & 7, (dsts >> 18) & 0xf, (dsts >> 22) & 1, (dsts >> 25) & 1, rd (d, 0xc40c));
}

// Stage 1: the class this board's controller will derive from, as the kernelcache has it
void abiCheck (void)
{
  const OSReturn loaded = OSKextLoadKextWithIdentifier ("com.apple.driver.AppleUSBXDCI");
  IOLog ("s9usb: abi: load AppleUSBXDCI %#x\n", loaded);
  static const char *const kClasses[] = { "IOUSBDeviceController", "AppleUSBXDCI", "IOUSBDeviceInterface", "AppleUSBDeviceMux" };
  for (const char *name : kClasses) {
    const OSSymbol *symbol = OSSymbol::withCString (name);
    const OSMetaClass *meta = symbol ? OSMetaClass::getMetaClassWithName (symbol) : nullptr;
    if (symbol) symbol->release ();
    const OSMetaClass *super = meta ? meta->getSuperClass () : nullptr;
    IOLog ("s9usb: abi: %s metaclass %p, %u bytes, superclass %s %p, %u instances\n", name, meta, meta ? meta->getClassSize () : 0,
           super ? super->getClassName () : "-", super, meta ? meta->getInstanceCount () : 0);
  }
  // usb-xdci-21H461.json's unslid address; the prelink's slide (-0x1000000) may or may not apply to the kexts' data
  constexpr uintptr_t kMetaClass = 0xfffffff007b29010;
  const OSSymbol *symbol = OSSymbol::withCString ("AppleUSBXDCI");
  const OSMetaClass *meta = symbol ? OSMetaClass::getMetaClassWithName (symbol) : nullptr;
  if (symbol) symbol->release ();
  const uintptr_t at = reinterpret_cast<uintptr_t> (meta);
  const bool match = meta && (at == kMetaClass || at == kMetaClass - 0x1000000) && meta->getClassSize () == 0x2440 && meta->getSuperClass () &&
                     !strcmp (meta->getSuperClass ()->getClassName (), "IOUSBDeviceController");
  IOLog ("s9usb: abi: AppleUSBXDCI %s (metaclass %#lx, recorded %#lx: slide %#lx; 0x2440 bytes, from IOUSBDeviceController)\n",
         match ? "matches" : "MISMATCH", (unsigned long) at, (unsigned long) kMetaClass, (unsigned long) (at - kMetaClass));
  native_s9_ufs_log_flush ();
}

// On a thread of its own, as sheng's UsbProbe.cpp loads the kext: not from inside a driver's start, where matching is in progress
void abiThread (void *, wait_result_t)
{
  IOSleep (3000);
  abiCheck ();
  thread_terminate (current_thread ());
}

}  // namespace

extern "C" void native_s9_usb_probe (void)
{
  unsigned enabled = 0;
  if (!PE_parse_boot_argn ("s9usbprobe", &enabled, sizeof (enabled)) || !enabled) return;
  IOLog ("s9usb: probe start (read only)\n");

  IOMemoryMap *gccMap, *smmuMap, *qusbMap = nullptr, *qmpMap = nullptr, *dwcMap = nullptr, *qsMap = nullptr;
  const uintptr_t gcc = mapPhys (kGcc, kGccSize, &gccMap);
  const uintptr_t smmu = mapPhys (kSmmu, kSmmuSize, &smmuMap);
  if (!gcc || !smmu) {
    IOLog ("s9usb: no GCC or SMMU mapping\n");
    if (gccMap) gccMap->release ();
    if (smmuMap) smmuMap->release ();
    return;
  }

  // 1. GCC
  const uint32_t gdscr = rd (gcc, 0xf004);
  const bool gdscOn = gdscr & 0x80000000u;   // GDSCR bit 31 PWR_ON
  IOLog ("s9usb: gcc: usb30_prim gdscr %#x (%s), bcr %#x, master_rcg cmd %#x cfg %#x, mock_utmi_rcg cmd %#x cfg %#x\n", gdscr,
         gdscOn ? "on" : "off", rd (gcc, 0xf000), rd (gcc, 0xf018), rd (gcc, 0xf01c), rd (gcc, 0xf030), rd (gcc, 0xf034));
  IOLog ("s9usb: gcc: qusb2phy_prim_bcr %#x usb3_phy_prim_bcr %#x usb3phy_phy_prim_bcr %#x\n", rd (gcc, 0x12000),
         rd (gcc, 0x50000), rd (gcc, 0x50004));
  bool on[sizeof (kBranches) / sizeof (kBranches[0])];
  for (unsigned i = 0; i < sizeof (kBranches) / sizeof (kBranches[0]); i++) {
    const uint32_t cbcr = rd (gcc, kBranches[i].at);
    on[i] = clkOn (cbcr);
    IOLog ("s9usb: gcc: %s (%#x) %#x (%s)\n", kBranches[i].name, kBranches[i].at, cbcr, on[i] ? "on" : "off");
  }
  const bool master = on[0], comAux = on[4], cfgNoc = on[6], ahb2phy = on[8];

  // 2. the PHYs, through the ahb2phy bridge
  if (ahb2phy) {
    const uintptr_t q = mapPhys (kQusb2, kQusb2Size, &qusbMap);
    if (q) {
      IOLog ("s9usb: qusb2: pwr_ctrl1 %#x pll_status %#x pll_core_input_override %#x intr_ctrl %#x\n", rd (q, 0x210),
             rd (q, 0x1a0), rd (q, 0xa8), rd (q, 0x230));
      IOLog ("s9usb: qusb2: port_tune1-5 %#x %#x %#x %#x %#x test1 %#x test2 %#x\n", rd (q, 0x240), rd (q, 0x244),
             rd (q, 0x248), rd (q, 0x24c), rd (q, 0x250), rd (q, 0x254), rd (q, 0x258));
    }
    if (comAux) {
      const uintptr_t m = mapPhys (kQmp, kQmpSize, &qmpMap);
      if (m) IOLog ("s9usb: qmp: dp_com 0 %#x 4 %#x 8 %#x c %#x, pcs pcs_status %#x powerdown %#x start %#x\n", rd (m, 0),
                    rd (m, 4), rd (m, 8), rd (m, 0xc), rd (m, 0x1d74), rd (m, 0x1c04), rd (m, 0x1c08));
    } else {
      IOLog ("s9usb: qmp: com_aux off, not read\n");
    }
  } else {
    IOLog ("s9usb: qusb2/qmp: ahb2phy off, not read\n");
  }

  // 5. the SMMU (before DWC3, to know whether its event address is physical)
  const uint32_t idr0 = rd (smmu, 0x20), idr1 = rd (smmu, 0x24);
  const unsigned pages = 1U << (((idr1 >> 28) & 7) + 1), banks = idr1 & 0xff, groups = idr0 & 0xff;
  bool physical = false, found = false;
  IOLog ("s9usb: smmu: scr0 %#x idr0 %#x idr1 %#x (%u groups, %u banks)\n", rd (smmu, 0), idr0, idr1, groups, banks);
  for (unsigned i = 0; i < groups && !(idr1 >> 31) && (pages + banks) * 4096 <= kSmmuSize; i++) {
    const uint32_t smr = rd (smmu, 0x800 + 4 * i);
    const uint32_t id = smr & 0x7fff, mask = (smr >> 16) & 0x7fff;
    if (!(smr & 0x80000000u) || ((id ^ kUsbSid) & ~mask & 0x7fff)) continue;
    found = true;
    const uint32_t s2cr = rd (smmu, 0xc00 + 4 * i), bank = s2cr & 0xff, type = (s2cr >> 16) & 3;
    IOLog ("s9usb: smmu: smr%u %#x (id %#x mask %#x) s2cr %#x (type %u, cb %u)\n", i, smr, id, mask, s2cr, type, bank);
    if (type == 0 && bank < banks) {
      const uintptr_t cb = smmu + (pages + bank) * 4096;
      const uint32_t cbar = rd (smmu, 0x1000 + 4 * bank), cba2r = rd (smmu, 0x1800 + 4 * bank), sctlr = rd (cb, 0);
      IOLog ("s9usb: smmu: cb%u cbar %#x cba2r %#x sctlr %#x (m %u, c %u) tcr %#x ttbr0 %#x:%#x mair0 %#x fsr %#x\n", bank, cbar,
             cba2r, sctlr, sctlr & 1, (sctlr >> 4) & 1, rd (cb, 0x30), rd (cb, 0x24), rd (cb, 0x20), rd (cb, 0x38), rd (cb, 0x58));
      physical = !(sctlr & 1);
    } else if (type == 1) {
      physical = true;   // bypass
    }
  }
  if (!found) IOLog ("s9usb: smmu: no group matches SID %#x\n", kUsbSid);

  // 3. and 4. DWC3 and QSCRATCH, only with the domain on and the controller's bus and master clocks running
  if (gdscOn && master && cfgNoc) {
    const uintptr_t d = mapPhys (kDwc3, kDwc3Size, &dwcMap);
    if (d) {
      IOLog ("s9usb: dwc3: gsnpsid %#x gctl %#x gsts %#x gsbuscfg0 %#x gsbuscfg1 %#x guctl %#x guctl1 %#x\n", rd (d, 0xc120),
             rd (d, 0xc110), rd (d, 0xc118), rd (d, 0xc100), rd (d, 0xc104), rd (d, 0xc12c), rd (d, 0xc11c));
      IOLog ("s9usb: dwc3: ghwparams0-7 %#x %#x %#x %#x %#x %#x %#x %#x\n", rd (d, 0xc140), rd (d, 0xc144), rd (d, 0xc148),
             rd (d, 0xc14c), rd (d, 0xc150), rd (d, 0xc154), rd (d, 0xc158), rd (d, 0xc15c));
      IOLog ("s9usb: dwc3: gusb2phycfg %#x gusb3pipectl %#x\n", rd (d, 0xc200), rd (d, 0xc2c0));
      const uint32_t lo = rd (d, 0xc400), hi = rd (d, 0xc404), size = rd (d, 0xc408);
      IOLog ("s9usb: dwc3: gevntadr %#x:%#x gevntsiz %#x (intmask %u, %u bytes) gevntcount %#x\n", hi, lo, size, size >> 31,
             size & 0xfffc, rd (d, 0xc40c));
      IOLog ("s9usb: dwc3: dcfg %#x devten %#x dalepena %#x dgcmd %#x\n", rd (d, 0xc700), rd (d, 0xc708), rd (d, 0xc720),
             rd (d, 0xc714));
      for (unsigned ep = 0; ep < 4; ep++)
        IOLog ("s9usb: dwc3: depcmd%u par2 %#x par1 %#x par0 %#x cmd %#x\n", ep, rd (d, 0xc800 + 16 * ep),
               rd (d, 0xc804 + 16 * ep), rd (d, 0xc808 + 16 * ep), rd (d, 0xc80c + 16 * ep));
      logDwc3 (d, "t0");
      const uint64_t event = (uint64_t (hi) << 32) | lo;
      if (physical && event && (size & 0xfffc) && event < 0x100000000ULL) {
        IOMemoryMap *evMap;
        const uintptr_t ev = mapPhys (event & ~0xfffULL, 0x2000, &evMap);
        if (ev) {
          const unsigned at = unsigned (event & 0xfff);
          IOLog ("s9usb: dwc3: event buffer words 0-7 %#x %#x %#x %#x %#x %#x %#x %#x\n", rd (ev, at), rd (ev, at + 4),
                 rd (ev, at + 8), rd (ev, at + 12), rd (ev, at + 16), rd (ev, at + 20), rd (ev, at + 24), rd (ev, at + 28));
          evMap->release ();
        }
      }
      const uintptr_t s = mapPhys (kQscratch, kQscratchSize, &qsMap);
      if (s)
        IOLog ("s9usb: qscratch: general_cfg %#x hs_phy_ctrl %#x ss_phy_ctrl %#x pwr_evnt_irq_stat %#x mask %#x\n", rd (s, 0x08),
               rd (s, 0x10), rd (s, 0x30), rd (s, 0x58), rd (s, 0x5c));
      native_s9_ufs_log_flush ();
      for (unsigned t = 1; t <= 4; t++) {
        spinMs (1000);
        char when[8];
        snprintf (when, sizeof (when), "t%us", t);
        logDwc3 (d, when);
      }
    }
  } else {
    IOLog ("s9usb: dwc3: not read (gdsc %d, master %d, cfg_noc axi %d)\n", gdscOn, master, cfgNoc);
  }

  IOMemoryMap *const maps[] = { gccMap, smmuMap, qusbMap, qmpMap, dwcMap, qsMap };
  for (IOMemoryMap *m : maps)
    if (m) m->release ();
  thread_t thread;
  if (enabled >= 2 && kernel_thread_start (abiThread, nullptr, &thread) == KERN_SUCCESS) thread_deallocate (thread);
  IOLog ("s9usb: probe done\n");
  native_s9_ufs_log_flush ();
}
