// SPDX-License-Identifier: BSD-2-Clause-Patent
// Sdm845Dwc3: the S9+'s USB port as an iOS USB device, behind Apple's own stack (HANDOFF "USB to the Mac", stages 2 and 3).
//
// As UniXNU's QcomDwc3 does on SM8550 (unixnu-ref/QcomDwc3, e4efe95), this class only supplies what an Apple SoC subclass of
// AppleUSBXDCI supplies: the register window, the interrupt, power and the PHY. The DWC3 programming model and everything above it
// (IOUSBDeviceFamily, AppleUSBDeviceMux, configd, lockdownd) are the system's, unchanged. The ABI is 21H461's
// (package/OriginalUsbXdciABI.h, scripts/gen-usb-xdci-21H461.py); the template for the hooks is AppleT8011USBXDCI. On the iOS 27
// fileset kernel (24B156) build-sdm845-ufs-probe.py --fileset compiles a copy beside a header generated from
// package/usb-xdci-24B156.json (scripts/audit-usb-xdci-fileset.py), which defines XDCI_ABI_24B156: 24A446's layout, as
// QcomDwc3 has it there.
//
// What differs from sheng, from stage 0 (m5-usb0a): UEFI leaves the GDSC, every clock, the VBUS override and the DWC3 core
// (halted, clean) as they need to be, so there are no rails, GDSCs, clocks, repeater, retimer or UCSI here. What is left:
//   - the QUSB2 PHY, which UsbConfigDxe powers down at ExitBootServices (PWR_CTRL1 0x23): power down cleared, as Linux's
//     qusb2_phy_power_on ends, with UEFI's own tuning kept; then the PLL status
//   - the UTMI clock in QSCRATCH, since the QMP USB 3 PHY isn't running (USB 2 first; USB 3 is stage 6)
//   - stage 6, s9usb3=1 (or 2 for the flipped plug): the QMP USB3/DP combo PHY at 0x088e8000 as Lineage programs it (its device
//     tree's sequence, package/QcomQmpUsb3Sdm845.h), the PIPE clock kept and the controller at SuperSpeed. If the PHY doesn't
//     start, USB 2 as before.
//   - DMA coherence: SID 0x740 translates through bank 1 with translation off, so the master is non-coherent and AppleUSBXDCI does
//     no cache maintenance. Its group is pointed at a bank of its own with QcomDwc3's identity map: DRAM in 1 GiB blocks, Normal
//     write-back inner shareable (s9usbsmmu=0 leaves it as UEFI set it)
//
// s9usb=1 brings the hardware up and logs it (stage 2); s9usb=2 also loads AppleUSBXDCI, registers the classes and publishes the
// controller (stage 3). Lines start "s9usb:".
#include "OriginalUsbXdciABI.h"
#include "QcomQmpUsb3Sdm845.h"
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOPlatformExpert.h>
#include <libkern/OSKextLib.h>
#include <libkern/c++/OSMetaClass.h>
#include <kern/thread.h>
#include <kern/clock.h>
#include <pexpert/pexpert.h>

extern "C" {
IOReturn armcpu_spi_attach(uint32_t intid, bool edge, void (*handler)(void *), void *context, uint32_t *readback, uint64_t *router);
IOReturn armcpu_spi_mask(uint32_t intid, bool masked);
void native_s9_ufs_log_flush(void);   // Sdm845UfsProbe.cpp
void native_s9_usb_start(void);
// This archive's module, for OSMetaClass::preModLoad (as sheng's UsbProbe.cpp registers QcomDwc3's classes)
extern kmod_info_t g_kernel_kmod_info;
void sdm845_dwc3_static_init(void) __asm__("__GLOBAL__sub_I_Sdm845Dwc3.cpp");
}

namespace {
constexpr uint64_t kCore = 0x0a600000, kAppleWindow = kCore + 0xc000, kQscratch = 0x0a6f8800, kQusb2 = 0x088e2000,
                   kSmmu = 0x15000000, kQmp = 0x088e8000, kGcc = 0x00100000;
constexpr uint32_t kIrq = 133 + 32, kSid = 0x740;
struct Region { IOMemoryMap *map; volatile uint32_t *va; };
Region gScratch, gPhy, gSmmu;
bool gSuperSpeed;
unsigned gSmmuBank = ~0u, gSmmuPages, gSmmuSlot = ~0u;

void barrier() { __asm__ volatile("dsb sy" ::: "memory"); }
bool mapRegion(Region &r, uint64_t pa, uint64_t bytes)
{
  IODeviceMemory *d = IODeviceMemory::withRange(pa, bytes);
  r.map = d ? d->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
  OSSafeReleaseNULL(d);
  r.va = r.map ? reinterpret_cast<volatile uint32_t *>(r.map->getVirtualAddress()) : nullptr;
  // root68: the worker ended without a line; a refused mapping was the only silent way out
  if (!r.va) IOLog("s9usb: map %#llx (%#llx bytes) failed\n", (unsigned long long) pa, (unsigned long long) bytes);
  return r.va != nullptr;
}
void spinUs(uint64_t us)
{
  uint64_t start = mach_absolute_time(), span;
  nanoseconds_to_absolutetime(us * NSEC_PER_USEC, &span);
  while (mach_absolute_time() - start < span) __asm__ volatile("yield");
}

// The QUSB2 PHY (phy-qcom-qusb2.c, sdm845_regs_layout): PWR_CTRL1 0x210 (bit 0 POWER_DOWN), PLL status 0x1a0 (bit 0 CORE_READY).
// Its registers are byte-wide.
bool phyPowerOn()
{
  if (!mapRegion(gPhy, kQusb2, 0x400)) return false;
  volatile uint32_t *pwr = gPhy.va + 0x210 / 4, *status = gPhy.va + 0x1a0 / 4;
  const uint32_t before = *pwr & 0xff;
  *pwr = before & ~1u;
  barrier();
  bool ready = false;
  for (unsigned i = 0; i < 100 && !ready; ++i) {
    spinUs(50);
    ready = *status & 1u;
  }
  IOLog("s9usb: qusb2: pwr_ctrl1 %#x -> %#x, pll status %#x (%s), tune1-5 %#x %#x %#x %#x %#x\n", before, *pwr & 0xff, *status & 0xff,
        ready ? "ready" : "NOT ready", gPhy.va[0x240 / 4] & 0xff, gPhy.va[0x244 / 4] & 0xff, gPhy.va[0x248 / 4] & 0xff,
        gPhy.va[0x24c / 4] & 0xff, gPhy.va[0x250 / 4] & 0xff);
  return ready;
}

// QSCRATCH GENERAL_CFG: the UTMI clock in place of the PIPE clock (dwc3-qcom.c dwc3_qcom_select_utmi_clk)
void selectUtmiClock()
{
  volatile uint32_t *cfg = gScratch.va + 0x8 / 4;
  const uint32_t before = *cfg;
  *cfg = *cfg | 1u << 8; barrier(); spinUs(1000);
  *cfg = *cfg | 1u | 1u << 3; barrier(); spinUs(1000);
  *cfg = *cfg & ~(1u << 8); barrier();
  IOLog("s9usb: qscratch: general_cfg %#x -> %#x (UTMI clock)\n", before, *cfg);
}
void vbusOverride(bool on)
{
  volatile uint32_t *ss = gScratch.va + 0x30 / 4, *hs = gScratch.va + 0x10 / 4;
  const uint32_t ssBits = 1u << 24, hsBits = 1u << 20 | 1u << 28;
  if (on) { *ss = *ss | ssBits; *hs = *hs | hsBits; } else { *ss = *ss & ~ssBits; *hs = *hs & ~hsBits; }
  barrier();
}

// Stage 6: the QMP USB3/DP combo PHY in USB 3 mode, as Linux's qmp_combo_com_init and qmp_combo_usb_power_on do, with Lineage's
// own table. The downstream driver's "global reset" first: GCC_USB3_PHY_PRIM_BCR (0x50000) and GCC_USB3_DP_PHY_PRIM_BCR (0x50008).
// The Type-C mux takes the lane from software: SW_PORTSELECT_MUX (bit 1) and SW_PORTSELECT (bit 0, the flipped plug); Lineage
// wrote 3 for the cable as it was plugged on 2026-11-19 ("USB DP QMP PHY: Update TYPEC CTRL(3)").
// The SerDes and PCS status (qserdes-com-v3, pcs-v3): SYSCLK_DET_COMP_STATUS 0x058, CMN_STATUS 0x124, RESET_SM_STATUS 0x128,
// C_READY_STATUS 0x158 (bit 0, the PLL); PCS_STATUS 0x174 (bit 6 PHYSTATUS), STATUS2 0x178, STATUS3 0x17c, COM_RESET_STATUS 0x180.
// The registers are byte-wide (a 32-bit read repeats the byte), so each is masked to its byte.
void qmpStatus(const char *when)
{
  Region phy = {};
  if (!mapRegion(phy, kQmp, 0x3000)) return;
  auto b = [&](uint32_t o) { return *reinterpret_cast<volatile uint32_t *>(reinterpret_cast<volatile uint8_t *>(phy.va) + o) & 0xff; };
  IOLog("s9usb: qmp %s: sysclk_det %#x cmn %#x reset_sm %#x c_ready %#x; pcs status %#x %#x %#x com_reset %#x; typec %#x mode %#x "
        "swi %#x com_reset_ctl %#x ovrd %#x pwr %#x\n", when, b(0x1058), b(0x1124), b(0x1128), b(0x1158), b(0x1d74), b(0x1d78), b(0x1d7c),
        b(0x1d80), b(kQmpComTypec), b(kQmpComMode), b(kQmpComSwi), b(kQmpComReset), b(kQmpComResetOvrd), b(kQmpComPower));
  phy.map->release();
}
// m5-ss2: UEFI leaves the PHY on Lineage's table (108 of 109 registers the same) with the PLL locked (C_READY 1) but PHYSTATUS
// set. m5-ss3: any restart of the SerDes, even a PCS reset pulse alone, loses that lock and it never comes back (C_READY 0,
// RESET_SM 0xc8). Ghidra on UsbConfigDxe (InitSSUSBPhy, 0xb3f4/0xe0b8): UEFI gates the pipe clock, pulses GCC_USB3_PHY_PRIM_BCR
// (0x50000) and GCC_USB3PHY_PHY_PRIM_BCR (0x50004), ungates it, writes its table, the Type-C select, DP_COM SW_RESET 0, PCS
// SW_RESET 0 and START 3. While it runs it holds an NPA vote on /pmic/client/usb_ss1, the PHY's supplies. m5-ss4: REFGEN on
// (0x0ff1000; UEFI leaves BIAS_EN 4, BG_CTRL 1) didn't help either.
//
// m5-ss5, s9usbvote=1: the supplies. Lineage's device tree gives the PHY vdd = PM8998 L5 (0.8 V, also the QUSB2 PHY's) and core =
// L26 (1.2 V, also the UFS PHY's vdda-pll). Both still run something, so the suspect is their mode: UEFI's vote gone, low power
// mode can't feed the PLL's calibration. First the PMIC's own registers over SPMI (read only), then an RPMh vote of high power
// mode (PMIC4 LDO mode 7) on ldoa5 and ldoa26 through the apps RSC, then the registers again.

// SPMI, PMIC arbiter v3 (spmi@c440000: core 0x0c440000, observer channels 0x0e600000 + 0x8000 * channel; U-Boot's spmi-msm.c).
// The channel map is core + 0x800 + 4 * channel: slave id in bits 19:16, peripheral in 15:8.
int spmiRead(unsigned sid, unsigned pid, unsigned off)
{
  Region core = {};
  if (!mapRegion(core, 0x0c440000, 0x2000)) return -1;
  int channel = -1;
  for (unsigned i = 0; i < 128 && channel < 0; ++i) {
    const uint32_t v = core.va[(0x800 + 4 * i) / 4];
    if (((v >> 16) & 0xf) == sid && ((v >> 8) & 0xff) == pid) channel = (int) i;
  }
  core.map->release();
  if (channel < 0) return -2;
  Region obs = {};
  if (!mapRegion(obs, 0x0e600000 + 0x8000ull * (unsigned) channel, 0x1000)) return -3;
  obs.va[0x4 / 4] = 0;                                               // CONFIG: no interrupt
  obs.va[0x0 / 4] = 1u << 27 | (off & 0xff) << 4;                    // CMD0: extended register read long, one byte
  barrier();
  uint32_t status = 0;
  for (unsigned i = 0; i < 10000 && !status; ++i) { status = obs.va[0x8 / 4]; if (!status) spinUs(1); }
  const int value = status == 1 ? (int) (obs.va[0x18 / 4] & 0xff) : -(int) (0x100 | status);
  obs.map->release();
  return value;
}
// A PM8998 LDO (SID 1, peripheral 0x40 + n - 1): type/subtype 0x04/0x05, STATUS1 0x08 (bit 7 ready), VSET 0x40/0x41 (mV),
// MODE 0x45 (bit 7 high power, bit 6 auto), EN_CTL 0x46 (bit 7)
void ldoLog(const char *when, unsigned n)
{
  const unsigned pid = 0x40 + n - 1;
  const int vl = spmiRead(1, pid, 0x40), vh = spmiRead(1, pid, 0x41);
  IOLog("s9usb: pm8998 l%u %s: type %#x/%#x status %#x vset %d mV mode %#x en %#x\n", n, when, spmiRead(1, pid, 0x04),
        spmiRead(1, pid, 0x05), spmiRead(1, pid, 0x08), vl >= 0 && vh >= 0 ? vl | vh << 8 : -1, spmiRead(1, pid, 0x45),
        spmiRead(1, pid, 0x46));
}

// cmd-db (0x85fe0000, as Sdm845GpuProbe.cpp's cmdDbStage reads it): a resource's RPMh address by its id
uint32_t cmdDbAddr(const char *name)
{
  Region db = {};
  if (!mapRegion(db, 0x85fe0000, 0x20000)) return 0;
  const volatile uint8_t *b = reinterpret_cast<const volatile uint8_t *>(db.va);
  uint32_t found = 0;
  if (db.va[1] == 0x0c0330dbu) {
    const unsigned data = 8 + 8 * 16 + 8;
    for (unsigned s = 0; s < 8 && !found; ++s) {
      const volatile uint8_t *h = b + 8 + 16 * s;
      const unsigned hoff = h[2] | h[3] << 8, cnt = h[6] | h[7] << 8;
      for (unsigned e = 0; e < cnt && !found; ++e) {
        const unsigned at = data + hoff + 24 * e;
        if (at + 24 > 0x20000) break;
        bool same = true;
        for (unsigned k = 0; k < 8 && same; ++k) {
          const char want = name[k];
          same = b[at + k] == (uint8_t) want;
          if (!want) break;
        }
        if (same) found = db.va[(at + 16) / 4];
      }
    }
  }
  db.map->release();
  return found;
}

// RPMh through the apps RSC's DRV 2 (0x179e0000, qcom,drv-id 2), TCS block at +0xd00, TCS 0 (the first ACTIVE_TCS), one
// command, as U-Boot's rpmh-rsc.c sends it. Register offsets by the RSC's major version (2.7 or 3.0).
bool rpmhSend(uint32_t addr, uint32_t data, bool read, uint32_t *response)
{
  Region drv = {};
  if (!mapRegion(drv, 0x179e0000, 0x10000)) return false;
  const uint32_t id = drv.va[0];
  const bool v3 = ((id >> 16) & 0xff) >= 3;
  // one command, number 0, so the per-command stride (20, or 24 on 3.0) doesn't come in
  const uint32_t waitCmpl = v3 ? 0x20 : 0x10, control = v3 ? 0x24 : 0x14, status = v3 ? 0x28 : 0x18,
                 cmdEnable = v3 ? 0x2c : 0x1c, msgid = v3 ? 0x34 : 0x30, cmdAddr = v3 ? 0x38 : 0x34, cmdData = v3 ? 0x3c : 0x38,
                 cmdStatus = v3 ? 0x40 : 0x3c, cmdResp = v3 ? 0x44 : 0x40;
  volatile uint8_t *tcs = reinterpret_cast<volatile uint8_t *>(drv.va) + 0xd00;   // TCS 0: no further offset
  auto r = [&](uint32_t o) { return *reinterpret_cast<volatile uint32_t *>(tcs + o); };
  auto w = [&](uint32_t o, uint32_t v) { *reinterpret_cast<volatile uint32_t *>(tcs + o) = v; barrier(); };
  bool ok = false;
  if (!r(status)) {
    IOLog("s9usb: rpmh: rsc %#x, TCS 0 busy\n", id);
  } else {
    w(0x0, r(0x0) | 1u);                                              // IRQ_ENABLE, so IRQ_STATUS reports TCS 0
    w(0x8, 1u);                                                       // IRQ_CLEAR
    w(msgid, 8u | (read ? 0 : 1u << 16) | 1u << 8);                   // length 8, write, response required
    w(cmdAddr, addr);
    if (!read) w(cmdData, data);
    w(cmdEnable, 1u);
    w(waitCmpl, 1u);
    w(control, r(control) & ~(1u << 24));
    w(control, 1u << 16);                                             // AMC mode, then trigger
    w(control, 1u << 16 | 1u << 24);
    unsigned i = 0;
    for (; i < 100000 && !(r(0x4) & 1u); ++i) spinUs(1);
    for (; i < 200000 && !(r(cmdStatus) & 1u << 16); ++i) spinUs(1);
    ok = (r(cmdStatus) & 1u << 16) != 0;
    if (read && response) *response = r(cmdResp);
    w(control, r(control) & ~(1u << 24));
    w(0x8, 1u);
    w(cmdEnable, 0);
  }
  drv.map->release();
  return ok;
}
void ldoVote()
{
  static const char *const kNames[] = {"ldoa5", "ldoa26"};
  for (const char *name : kNames) {
    const uint32_t base = cmdDbAddr(name);
    uint32_t before = ~0u, after = ~0u;
    if (!base) { IOLog("s9usb: rpmh: %s not in cmd-db\n", name); continue; }
    const bool readBefore = rpmhSend(base + 8, 0, true, &before);
    const bool wrote = rpmhSend(base + 8, 7, false, nullptr);           // VRM mode: PMIC4 LDO high power
    const bool readAfter = rpmhSend(base + 8, 0, true, &after);
    IOLog("s9usb: rpmh: %s at %#x: mode %#x (%d) -> vote 7 (%d) -> %#x (%d)\n", name, base, before, readBefore, wrote, after,
          readAfter);
  }
}

Region gRefgen;
void refgenLog(const char *when)
{
  if (!gRefgen.va && !mapRegion(gRefgen, 0x0ff1000, 0x1000)) return;
  IOLog("s9usb: refgen %s: 08 %#x 14 %#x\n", when, gRefgen.va[2] & 0xff, gRefgen.va[5] & 0xff);
}
// One bring-up: UEFI's block reset (pipe clock gated over it), Linux's DP_COM setup (mode USB3+DP, as Lineage), the PCS powered
// up, Lineage's table, then the resets released and the start
bool qmpStep(unsigned step, bool reverse, Region &phy, Region &bcr, Region &clk)
{
  volatile uint8_t *base = reinterpret_cast<volatile uint8_t *>(phy.va);
  auto rd = [&](uint32_t o) { return *reinterpret_cast<volatile uint32_t *>(base + o) & 0xff; };
  auto wr = [&](uint32_t o, uint32_t v) { *reinterpret_cast<volatile uint32_t *>(base + o) = v; barrier(); };
  clk.va[0x54 / 4] = clk.va[0x54 / 4] & ~1u;
  bcr.va[0] = bcr.va[0] | 1u; bcr.va[1] = bcr.va[1] | 1u; barrier(); spinUs(100);
  bcr.va[1] = bcr.va[1] & ~1u; bcr.va[0] = bcr.va[0] & ~1u; barrier(); spinUs(100);
  clk.va[0x54 / 4] = clk.va[0x54 / 4] | 1u;
  barrier();
  wr(kQmpComPower, 1u);
  wr(kQmpComResetOvrd, 0xfu);
  wr(kQmpComTypec, 1u << 1 | (reverse ? 1u : 0));
  wr(kQmpComMode, 3u);
  wr(kQmpComResetOvrd, 0);
  wr(kQmpComSwi, 0);
  wr(kQmpComReset, 0);
  wr(kQmpClamp, 1u);                                      // CLAMP_EN is clamp_n: 1 is normal operation (Linux sets it on resume); m5-ss6
  wr(kQmpPowerDown, 1u);
  for (const auto &w : kQmpUsb3Init) wr(w.offset, w.value);
  wr(kQmpReset, 0);
  wr(kQmpStart, 3);
  bool ok = false;
  unsigned waited = 0;
  for (; waited < 250 && !ok; ++waited) {
    ok = !(rd(kQmpStatus) & 1u << 6);                     // PHYSTATUS clears once the PIPE clock runs
    if (!ok) spinUs(200);
  }
  qmpStatus(ok ? "up" : "stuck");
  IOLog("s9usb: qmp: step %u: %s, lane %s, after %u us\n", step, ok ? "up" : "NOT up", reverse ? "B (flipped)" : "A", waited * 200);
  return ok;
}
// m5-ss6: with UEFI's whole image written back the PHY still didn't lock, and the only register left different was the PCS misc
// CLAMP_ENABLE (0x1a0c): UEFI 1, every bring-up here 0. In Linux it is CLAMP_EN of an active-low clamp (qmp_combo_disable_
// autonomous_mode sets it for normal mode, enable_ clears it for suspend), so 0 held the PHY's I/O clamped all along.
// m5-ss6: the PHY's register image (DP_COM 0x0-0x3c and the USB side 0x1000-0x1ffc: SerDes, TX/RX A and B, PCS misc, PCS),
// one byte per 32-bit register, as UEFI leaves it and after a bring-up. The DP side (0x2000 up) isn't read: with mode USB3 only
// it may be unclocked.
constexpr unsigned kImage = 16 + 1024;
uint8_t gImgUefi[kImage], gImgNow[kImage];
uint32_t imgOffset(unsigned i) { return i < 16 ? 4 * i : 0x1000 + 4 * (i - 16); }
void imgTake(Region &phy, uint8_t *img)
{
  volatile uint8_t *base = reinterpret_cast<volatile uint8_t *>(phy.va);
  for (unsigned i = 0; i < kImage; ++i) img[i] = (uint8_t) (*reinterpret_cast<volatile uint32_t *>(base + imgOffset(i)) & 0xff);
}
void imgDiff(const char *what, const uint8_t *a, const uint8_t *b)
{
  char line[200];
  unsigned used = 0, shown = 0, total = 0;
  for (unsigned i = 0; i < kImage; ++i) {
    if (a[i] == b[i]) continue;
    ++total;
    if (shown >= 192) continue;
    used += (unsigned) snprintf(line + used, sizeof line - used, " %x:%x/%x", imgOffset(i), a[i], b[i]);
    if (++shown % 10 == 0) { IOLog("s9usb: qmp %s:%s\n", what, line); used = 0; }
  }
  if (used) IOLog("s9usb: qmp %s:%s\n", what, line);
  IOLog("s9usb: qmp %s: %u registers differ (offset:uefi/now)\n", what, total);
}
// Step 1: after the block reset, UEFI's whole image back (all but the PCS reset and start, and DP_COM's reset bits), then the
// reset released and the start
bool qmpRestore(bool reverse, Region &phy, Region &bcr, Region &clk)
{
  volatile uint8_t *base = reinterpret_cast<volatile uint8_t *>(phy.va);
  auto rd = [&](uint32_t o) { return *reinterpret_cast<volatile uint32_t *>(base + o) & 0xff; };
  auto wr = [&](uint32_t o, uint32_t v) { *reinterpret_cast<volatile uint32_t *>(base + o) = v; barrier(); };
  clk.va[0x54 / 4] = clk.va[0x54 / 4] & ~1u;
  bcr.va[0] = bcr.va[0] | 1u; bcr.va[1] = bcr.va[1] | 1u; barrier(); spinUs(100);
  bcr.va[1] = bcr.va[1] & ~1u; bcr.va[0] = bcr.va[0] & ~1u; barrier(); spinUs(100);
  clk.va[0x54 / 4] = clk.va[0x54 / 4] | 1u;
  barrier();
  wr(kQmpComPower, 1u);
  wr(kQmpComResetOvrd, 0xfu);
  wr(kQmpComTypec, 1u << 1 | (reverse ? 1u : 0));
  wr(kQmpComMode, gImgUefi[kQmpComMode / 4]);
  wr(kQmpComResetOvrd, 0);
  wr(kQmpComSwi, 0);
  wr(kQmpComReset, 0);
  for (unsigned i = 16; i < kImage; ++i) {
    const uint32_t o = imgOffset(i);
    if (o == kQmpReset || o == kQmpStart) continue;
    wr(o, gImgUefi[i]);
  }
  wr(kQmpClamp, 1u);                                      // CLAMP_EN is clamp_n: 1 is normal operation (Linux sets it on resume); m5-ss6
  wr(kQmpPowerDown, 1u);
  wr(kQmpReset, 0);
  wr(kQmpStart, 3);
  bool ok = false;
  unsigned waited = 0;
  for (; waited < 250 && !ok; ++waited) {
    ok = !(rd(kQmpStatus) & 1u << 6);
    if (!ok) spinUs(200);
  }
  qmpStatus(ok ? "restored, up" : "restored, stuck");
  IOLog("s9usb: qmp: step 1 (UEFI's image back): %s after %u us\n", ok ? "up" : "NOT up", waited * 200);
  return ok;
}
bool qmpInit(bool reverse)
{
  Region phy = {}, bcr = {}, clk = {};
  if (!mapRegion(phy, kQmp, 0x3000) || !mapRegion(bcr, kGcc + 0x50000, 0x1000) || !mapRegion(clk, kGcc + 0xf000, 0x1000)) return false;
  volatile uint8_t *base = reinterpret_cast<volatile uint8_t *>(phy.va);
  auto rd = [&](uint32_t o) { return *reinterpret_cast<volatile uint32_t *>(base + o) & 0xff; };
  // the PHY's clocks (UEFI leaves them on, m5-usb0a): aux 0xf04c, com aux 0xf050, pipe 0xf054; CBCR bit 31 is CLK_OFF
  IOLog("s9usb: qmp: before: pcs status %#x, typec %#x, mode %#x, clamp %#x; cbcr aux %#x com aux %#x pipe %#x\n", rd(kQmpStatus),
        rd(kQmpComTypec), rd(kQmpComMode), rd(kQmpClamp), clk.va[0x4c / 4], clk.va[0x50 / 4], clk.va[0x54 / 4]);
  unsigned differ = 0;
  for (const auto &w : kQmpUsb3Init) {
    const uint32_t now = rd(w.offset);
    if (now == w.value) continue;
    if (differ++ < 12) IOLog("s9usb: qmp: uefi %#x = %#x, table %#x\n", w.offset, now, w.value);
  }
  IOLog("s9usb: qmp: %u of %u registers differ from the table\n", differ, (unsigned) (sizeof kQmpUsb3Init / sizeof kQmpUsb3Init[0]));
  qmpStatus("uefi");
  refgenLog("uefi");
  unsigned vote = 0;
  PE_parse_boot_argn("s9usbvote", &vote, sizeof vote);
  ldoLog("uefi", 5); ldoLog("uefi", 26);
  if (vote) {
    ldoVote();
    spinUs(1000);
    ldoLog("voted", 5); ldoLog("voted", 26);
  }
  imgTake(phy, gImgUefi);
  bool ok = qmpStep(0, reverse, phy, bcr, clk);
  imgTake(phy, gImgNow);
  imgDiff("diff", gImgUefi, gImgNow);
  if (!ok) {
    ok = qmpRestore(reverse, phy, bcr, clk);
    imgTake(phy, gImgNow);
    imgDiff("diff after restore", gImgUefi, gImgNow);
  }
  IOLog("s9usb: qmp: %s; cbcr pipe %#x\n", ok ? "up" : "NOT up", clk.va[0x54 / 4]);
  phy.map->release(); bcr.map->release(); clk.map->release();
  return ok;
}

// QcomDwc3's smmuIdentity, for a stream that already has a group (UsbStartDxe's SMR7 for SID 0x740): a bank no group uses and
// no one left enabled gets a stage 1 identity map of DRAM, write-back inner shareable, and the group's S2CR is pointed at it.
// The firmware drops S2CR writes of the fault type (m4-gpu notes); a translate-type write is what this does.
IOBufferMemoryDescriptor *gSmmuTable;
constexpr uint32_t kCbSctlr = 0x0, kCbTcr2 = 0x10, kCbTtbr0 = 0x20, kCbTtbr1 = 0x28, kCbTcr = 0x30, kCbMair0 = 0x38, kCbMair1 = 0x3c,
                   kCbFsr = 0x58, kCbTlbiAll = 0x618, kCbTlbSync = 0x7f0, kCbTlbStatus = 0x7f4;
bool smmuIdentity()
{
  if (!mapRegion(gSmmu, kSmmu, 0x80000)) return false;
  const uint32_t idr0 = gSmmu.va[0x20 / 4], idr1 = gSmmu.va[0x24 / 4];
  const unsigned groups = idr0 & 255, banks = idr1 & 255, pages = 1u << (((idr1 >> 28) & 7) + 1);
  if ((idr1 >> 31) || !groups || banks < 2 || (pages + banks) * 4096u > 0x80000u) return false;
  uint64_t used[4] = {};
  unsigned slot = ~0u;
  for (unsigned i = 0; i < groups; ++i) {
    const uint32_t smr = gSmmu.va[(0x800 + 4 * i) / 4];
    if (!(smr & 0x80000000u)) continue;
    const uint32_t s2cr = gSmmu.va[(0xc00 + 4 * i) / 4];
    if (((s2cr >> 16) & 3) == 0) used[(s2cr & 255) / 64] |= 1ull << ((s2cr & 255) % 64);
    if (((((smr & 0x7fff) ^ kSid) & ~((smr >> 16) & 0x7fff)) & 0x7fff) == 0) slot = i;
  }
  if (slot == ~0u) { IOLog("s9usb: smmu: no group for SID %#x\n", kSid); return false; }
  unsigned bank = ~0u;
  for (unsigned b = banks - 1; b-- > 2;) {
    if ((used[b / 64] >> (b % 64)) & 1) continue;
    if (gSmmu.va[(pages + b) * 1024] & 1u) continue;
    bank = b;
    break;
  }
  if (bank == ~0u) { IOLog("s9usb: smmu: no free bank\n"); return false; }
  gSmmuTable = IOBufferMemoryDescriptor::withOptions((IOOptionBits) kIODirectionInOut | (IOOptionBits) kIOMemoryPhysicallyContiguous,
                                                     4096, 4096);
  if (!gSmmuTable || gSmmuTable->prepare() != kIOReturnSuccess) return false;
  uint64_t *table = static_cast<uint64_t *>(gSmmuTable->getBytesNoCopy());
  bzero(table, 4096);
  // T0SZ 28: 64 GiB from a level 1 table. Blocks from 2 GiB (DRAM starts at 0x80000000): AF, inner shareable, AP read/write, attribute 0
  for (uint64_t i = 2; i < 64; ++i) table[i] = i << 30 | 1ull << 10 | 3ull << 8 | 1ull << 6 | 1ull;
  for (uintptr_t at = reinterpret_cast<uintptr_t>(table); at < reinterpret_cast<uintptr_t>(table) + 4096; at += 64)
    __asm__ volatile("dc civac, %0" :: "r"(at) : "memory");
  barrier();
  const uint64_t tablePa = gSmmuTable->getPhysicalSegment(0, nullptr, 0);
  volatile uint32_t *cb = gSmmu.va + (pages + bank) * 1024;
  gSmmu.va[(0x1800 + 4 * bank) / 4] = 1;                                   // CBA2R: AArch64
  gSmmu.va[(0x1000 + 4 * bank) / 4] = 1u << 16 | 0xfu << 12 | 3u << 8;     // CBAR: stage 1 with stage 2 bypass
  cb[kCbTcr2 / 4] = 2u | 7u << 15;                                         // 40-bit output
  cb[kCbTcr / 4] = 28u | 1u << 8 | 1u << 10 | 3u << 12 | 1u << 23;         // walks cacheable inner shareable, 4 KiB, no TTBR1
  cb[kCbTtbr0 / 4] = (uint32_t) tablePa; cb[kCbTtbr0 / 4 + 1] = (uint32_t) (tablePa >> 32);
  cb[kCbTtbr1 / 4] = 0; cb[kCbTtbr1 / 4 + 1] = 0;
  cb[kCbMair0 / 4] = 0xff; cb[kCbMair1 / 4] = 0;                           // attribute 0: Normal write-back
  barrier();
  cb[kCbTlbiAll / 4] = 0;
  cb[kCbTlbSync / 4] = 0;
  barrier();
  for (unsigned i = 0; i < 1000 && (cb[kCbTlbStatus / 4] & 1u); ++i) spinUs(10);
  cb[kCbFsr / 4] = cb[kCbFsr / 4];
  cb[kCbSctlr / 4] = 1u | 1u << 1 | 1u << 2 | 1u << 5 | 1u << 12;          // M, TRE, AFE, CFRE, ASIDPNE
  barrier();
  const uint32_t before = gSmmu.va[(0xc00 + 4 * slot) / 4];
  gSmmu.va[(0xc00 + 4 * slot) / 4] = bank;                                 // translate through the new bank
  barrier();
  gSmmuBank = bank; gSmmuPages = pages; gSmmuSlot = slot;
  const uint32_t after = gSmmu.va[(0xc00 + 4 * slot) / 4];
  IOLog("s9usb: smmu: smr%u %#x s2cr %#x -> %#x, cb%u sctlr %#x table %#llx\n", slot, gSmmu.va[(0x800 + 4 * slot) / 4], before, after,
        bank, cb[kCbSctlr / 4], tablePa);
  return (after & 255) == bank && (cb[kCbSctlr / 4] & 1u);
}
uint32_t smmuFault()
{
  return gSmmuBank == ~0u ? 0 : gSmmu.va[(gSmmuPages + gSmmuBank) * 1024 + kCbFsr / 4];
}

bool bringUp()
{
  if (!mapRegion(gScratch, kQscratch & ~0xfffull, 0x1000)) return false;
  gScratch.va += (kQscratch & 0xfff) / 4;
  unsigned smmu = 1;
  PE_parse_boot_argn("s9usbsmmu", &smmu, sizeof smmu);
  if (smmu && !smmuIdentity()) { IOLog("s9usb: stage 2: SMMU identity failed\n"); return false; }
  const bool phy = phyPowerOn();
  unsigned ss = 0;
  PE_parse_boot_argn("s9usb3", &ss, sizeof ss);
  gSuperSpeed = ss && qmpInit(ss == 2);
  if (!gSuperSpeed) selectUtmiClock();
  else IOLog("s9usb: qscratch: general_cfg %#x (PIPE clock kept)\n", gScratch.va[0x8 / 4]);
  vbusOverride(true);
  Region window = {};
  if (!mapRegion(window, kAppleWindow, 0x1000)) return false;
  const uint32_t id = window.va[0x120 / 4];
  IOLog("s9usb: stage 2: %s; gsnpsid %#x gctl %#x dctl %#x dsts %#x gusb2phycfg %#x\n", phy ? "up" : "PHY not ready", id,
        window.va[0x110 / 4], window.va[0x704 / 4], window.va[0x70c / 4], window.va[0x200 / 4]);
  window.map->release();
  return phy && (id & 0xffff0000u) == 0x55330000u;
}
}  // namespace

// For the audio codec's clock (Sdm845Audio.cpp): the same cmd-db lookup and one-command RPMh vote
extern "C" uint32_t s9_cmd_db_addr(const char *name) {return cmdDbAddr(name);}
extern "C" bool s9_rpmh_send(uint32_t addr, uint32_t data, bool read, uint32_t *response) {return rpmhSend(addr, data, read, response);}

// The controller's provider: the register window and the core interrupt, in the IOService terms IOFilterInterruptEventSource uses
// (QcomDwc3Nub, device role only)
class Sdm845Dwc3Nub : public IOService {
  OSDeclareDefaultStructors(Sdm845Dwc3Nub)
  IOInterruptAction action = nullptr;
  OSObject *target = nullptr;
  void *refcon = nullptr;
  bool attached = false;
public:
  static Sdm845Dwc3Nub *gNub;
  static volatile uint32_t gInterrupts;
  static void primary(void *)
  {
    gInterrupts = gInterrupts + 1;
    Sdm845Dwc3Nub *self = gNub;
    if (self && self->action) self->action(self->target, self->refcon, self, 0);
  }
  IOReturn getInterruptType(int source, int *type) override
  {
    if (source != 0 || !type) return kIOReturnNoInterrupt;
    *type = kIOInterruptTypeLevel;
    return kIOReturnSuccess;
  }
  IOReturn registerInterrupt(int source, OSObject *owner, IOInterruptAction handler, void *context) override
  {
    if (source != 0 || !handler) return kIOReturnNoInterrupt;
    if (action) return kIOReturnNoResources;
    target = owner; refcon = context; action = handler;
    __asm__ volatile("dmb ish" ::: "memory");
    if (!attached) {
      if (armcpu_spi_attach(kIrq, false, primary, nullptr, nullptr, nullptr) != kIOReturnSuccess) { action = nullptr; return kIOReturnNoResources; }
      attached = true;
    }
    armcpu_spi_mask(kIrq, true);
    return kIOReturnSuccess;
  }
  IOReturn unregisterInterrupt(int source) override
  {
    if (source != 0) return kIOReturnNoInterrupt;
    armcpu_spi_mask(kIrq, true);
    action = nullptr; target = nullptr; refcon = nullptr;
    return kIOReturnSuccess;
  }
  IOReturn enableInterrupt(int source) override
  {
    if (source != 0) return kIOReturnNoInterrupt;
    armcpu_spi_mask(kIrq, false);
    return kIOReturnSuccess;
  }
  IOReturn disableInterrupt(int source) override
  {
    if (source != 0) return kIOReturnNoInterrupt;
    armcpu_spi_mask(kIrq, true);
    return kIOReturnSuccess;
  }
};
OSDefineMetaClassAndStructors(Sdm845Dwc3Nub, IOService)
Sdm845Dwc3Nub *Sdm845Dwc3Nub::gNub;
volatile uint32_t Sdm845Dwc3Nub::gInterrupts;

// 21H461: the register map at +0x230 and its address at +0x238 (AppleT8011USBXDCI::start); the parameter block at +0x2410.
// 24B156: +0x448, +0x450 (AppleUSBXDCIARM::start) and +0x2628, the periodic count at +0x58c, as on 24A446.
#ifdef XDCI_ABI_24B156
static constexpr unsigned kXdciMap = 0x448, kXdciMapAddress = 0x450, kXdciParameters = 0x2628, kXdciPeriodic = 0x58c;
#else
static constexpr unsigned kXdciMap = 0x230, kXdciMapAddress = 0x238, kXdciParameters = 0x2410;
#endif
class Sdm845Dwc3Xdci : public AppleUSBXDCI {
  OSDeclareDefaultStructors(Sdm845Dwc3Xdci)
  uint32_t read(uint32_t offset) { return (*reinterpret_cast<volatile uint32_t **>(reinterpret_cast<uint8_t *>(this) + kXdciMapAddress))[offset / 4]; }
  void write(uint32_t offset, uint32_t value)
  {
    (*reinterpret_cast<volatile uint32_t **>(reinterpret_cast<uint8_t *>(this) + kXdciMapAddress))[offset / 4] = value;
    barrier();
  }
  uint32_t *parameters() { return reinterpret_cast<uint32_t *>(reinterpret_cast<uint8_t *>(this) + kXdciParameters); }
public:
  bool start(IOService *provider) override
  {
    uint8_t *self = reinterpret_cast<uint8_t *>(this);
    IOMemoryMap *map = provider->mapDeviceMemoryWithIndex(0, kIOMapInhibitCache);
    if (!map) return false;
    *reinterpret_cast<IOMemoryMap **>(self + kXdciMap) = map;
    *reinterpret_cast<uint64_t *>(self + kXdciMapAddress) = map->getVirtualAddress();
    IOLog("s9usb: xdci: start, window %#llx\n", (unsigned long long) map->getVirtualAddress());
    const bool started = AppleUSBXDCI::start(provider);
    IOLog("s9usb: xdci: AppleUSBXDCI::start %d\n", started);
    return started;
  }
  // False: IOUSBDeviceController builds the configuration list (Apple's SoC classes answer from an IOPort transport object; there's none)
  bool XDCI_KEEP_CONFIGURATIONS() override { return false; }
  bool XDCI_TRANSPORT_ACTIVE() override { return true; }
  IOReturn XDCI_POWER_ON() override
  {
    vbusOverride(true);
    IOLog("s9usb: xdci: power on, dsts %#x\n", read(0x70c));
    return kIOReturnSuccess;
  }
  IOReturn XDCI_POWER_OFF() override
  {
    vbusOverride(false);
    IOLog("s9usb: xdci: power off\n");
    return kIOReturnSuccess;
  }
  // One event buffer and interrupter (one line, INTID 165); the scale and the endpoint count are read in the reset, as QcomDwc3 does.
  // T8011 writes {4, 750, 16, 3} here.
  void XDCI_PARAMETERS() override
  {
    uint32_t *fields = parameters();
    fields[0] = 1; fields[1] = 0; fields[2] = 4; fields[3] = 4;
  }
  IOReturn XDCI_CONTROLLER_RESET() override
  {
    const IOReturn result = AppleUSBXDCI::XDCI_CONTROLLER_RESET();
    if (result != kIOReturnSuccess) {
      IOLog("s9usb: xdci: controllerReset %#x\n", result);
      return result;
    }
    uint32_t *fields = parameters();
    const uint32_t gctl = read(0x110);
    fields[1] = gctl >> 19;
    write(0x110, (gctl & ~(3u << 12)) | 2u << 12);   // device role
    // dwc3_gadget_setup_nump
    const uint32_t hw0 = read(0x140), hw6 = read(0x158), hw7 = read(0x15c);
    const uint32_t mdwidth = ((hw0 >> 8) & 0xffu) | ((hw6 >> 8) & 3u) << 8;
    const uint32_t ram2 = hw7 >> 16;
    const uint32_t nump = ram2 * mdwidth / 8 > 40 ? (ram2 * mdwidth / 8 - 40) / 1024 : 1;
    fields[2] = nump > 16 ? 16 : nump ? nump : 1;
    // The PHY's suspend from the core stays off (snps,dis_u2_susphy_quirk, snps,dis_enblslpm_quirk); SuperSpeed once the QMP PHY
    // runs (stage 6), else high speed
    write(0x200, read(0x200) & ~(1u << 6 | 1u << 8));
    write(0x2c0, read(0x2c0) & ~(1u << 17));
    write(0x700, (read(0x700) & ~7u) | (gSuperSpeed ? 4u : 0u));
    IOLog("s9usb: xdci: controllerReset done: dcfg %#x gctl %#x gusb2phycfg %#x nump %u scale %u, smmu fsr %#x\n", read(0x700),
          read(0x110), read(0x200), fields[2], fields[1], smmuFault());
    return result;
  }
#ifdef XDCI_ABI_24B156
  // The SoC's periodic bandwidth accounting (QcomDwc3's): nothing to vote for here
  uint32_t XDCI_PERIODIC_USAGE() override { return *reinterpret_cast<uint32_t *>(reinterpret_cast<uint8_t *>(this) + kXdciPeriodic) != 0; }
  void XDCI_PERIODIC_SET(uint32_t) override {}
  // 24B156 (as QcomDwc3 on 24A446): AppleUSBXDCI is a power-managed driver here (it overrides setPowerState and the domain
  // state methods), and power state 4 starts the bus, the cable-connected path of Apple's SoC classes; 0 takes it off
  IOReturn cable(bool connected)
  {
    const IOReturn result = changePowerStateTo(connected ? 4 : 0);
    IOLog("s9usb: xdci: power state %u requested: %#x\n", connected ? 4u : 0u, result);
    return result;
  }
#else
  void XDCI_SOC_HOOK_264() override {}
  void XDCI_SOC_HOOK_265() override {}
  // 21H461's way of reporting the cable (AppleT8011USBXDCI's slot 267): the family's gated cable handlers. A power state request
  // can't do it here: nothing in IOUSBDeviceFamily or AppleUSBXDCI calls PMinit, so it answers IOPMNotYetInitialized (m5-usb3c).
  IOReturn cable(bool connected)
  {
    if (connected) XDCI_CABLE_CONNECT(); else XDCI_CABLE_DISCONNECT();
    return kIOReturnSuccess;
  }
#endif
};
OSDefineMetaClassAndStructors(Sdm845Dwc3Xdci, AppleUSBXDCI)

namespace {
Sdm845Dwc3Xdci *gController;

bool publish()
{
  OSData *zero = OSData::withBytes("\0\0\0\0", 1);
  Sdm845Dwc3Nub *nub = OSTypeAlloc(Sdm845Dwc3Nub);
  IODeviceMemory *range = IODeviceMemory::withRange(kAppleWindow, 0x1000);
  OSArray *ranges = range ? OSArray::withObjects((const OSObject **) &range, 1) : nullptr;
  bool ok = nub && nub->init() && ranges && zero;
  if (ok) {
    nub->setDeviceMemory(ranges);
    nub->setName("usb-drd0");
    nub->setProperty("bus-number", zero);
    nub->setProperty("configuration-string", (void *) "standardMuxOnly", 16);
    nub->setProperty("u1-init-disable", true);
    nub->setProperty("u2-init-disable", true);
    ok = nub->attach(IOService::getPlatform());
  }
  OSSafeReleaseNULL(ranges); OSSafeReleaseNULL(range); OSSafeReleaseNULL(zero);
  if (!ok) { IOLog("s9usb: publish: no nub\n"); OSSafeReleaseNULL(nub); return false; }
  nub->registerService();
  Sdm845Dwc3Nub::gNub = nub;
  Sdm845Dwc3Xdci *controller = OSTypeAlloc(Sdm845Dwc3Xdci);
  if (!controller || !controller->init() || !controller->attach(nub)) { IOLog("s9usb: publish: no controller\n"); return false; }
  const bool started = controller->start(nub);
  IOLog("s9usb: publish: controller start %d\n", started);
  if (!started) { controller->detach(nub); return false; }
  gController = controller;
  // A host on the cable (UEFI's MAX77705 path is USB): lockdownd's launch event, then the family goes on the bus once configd's
  // description arrives
  IOService::getResourceService()->setProperty("AppleUSBCableType", "USBHost");
  return true;
}

void worker(void *, wait_result_t)
{
  unsigned mode = 0;
  PE_parse_boot_argn("s9usb", &mode, sizeof mode);
  IOSleep(3000);
  IOLog("s9usb: worker: mode %u, bringing the hardware up\n", mode);
  const bool up = bringUp();
  IOLog("s9usb: worker: bring-up %s\n", up ? "done" : "failed");
  native_s9_ufs_log_flush();
  if (up && mode >= 2) {
    const OSReturn loaded = OSKextLoadKextWithIdentifier("com.apple.driver.AppleUSBXDCI");
    IOLog("s9usb: stage 3: load AppleUSBXDCI %#x\n", loaded);
    void *handle = (loaded == kOSReturnSuccess || loaded == kOSKextReturnStartStopError) ? OSMetaClass::preModLoad(g_kernel_kmod_info.name)
                                                                                          : nullptr;
    if (handle) {
      sdm845_dwc3_static_init();
      const OSReturn registered = OSMetaClass::postModLoad(handle);
      IOLog("s9usb: stage 3: classes registered %#x\n", registered);
      if (registered == kOSReturnSuccess) publish();
    }
    native_s9_ufs_log_flush();
    // The link while the system's stack runs: every 2 s for a minute
    Region window = {};
    if (mapRegion(window, kAppleWindow, 0x1000)) {
      // A host on the cable, once the stack is up; the family waits for configd's description and its interface drivers itself
      // 24B156 (root72): the first request answered kIOPMNotYetInitialized (8); the family's power management starts later
      // (once configd's description arrives?), so it is asked again every 10 s until it is taken. The link is logged every 2 s for
      // a minute, then every 10 s for ten minutes, then as below.
      IOReturn cableResult = kIOReturnNotReady;
      if (gController) {
        cableResult = gController->cable(true);
        IOLog("s9usb: cable connect reported\n");
      }
      for (unsigned s = 2; s <= 600; s += s < 60 ? 2 : 10) {
        IOSleep(s <= 60 ? 2000 : 10000);
        if (gController && cableResult != kIOReturnSuccess && s % 10 == 0) {
          cableResult = gController->cable(true);
          if (cableResult == kIOReturnSuccess) IOLog("s9usb: cable connect taken at %us\n", s);
        }
        unsigned ssArg = 0;
        PE_parse_boot_argn("s9usb3", &ssArg, sizeof ssArg);
        if (ssArg && (s == 2 || s == 10 || s == 30 || s == 60 || s % 120 == 0)) qmpStatus("later");
        // DSTS bits 2:0 are the speed (4 SuperSpeed, 0 high speed); GDBGLTSSM (0x164) bits 25:22 the SuperSpeed link state
        IOLog("s9usb: t%us: dctl %#x dsts %#x devten %#x gevntcount %#x dalepena %#x irqs %u smmu fsr %#x ltssm %#x pipectl %#x\n",
              s, window.va[0x704 / 4], window.va[0x70c / 4], window.va[0x708 / 4], window.va[0x40c / 4], window.va[0x720 / 4],
              Sdm845Dwc3Nub::gInterrupts, smmuFault(), window.va[0x164 / 4], window.va[0x2c0 / 4]);
      }
      // cam29 lost the Mac's usbmuxd after 13 minutes with nothing logged on either side. So after the ten minutes: a line a minute, and one as
      // soon as the controller has been silent for 30 s (no interrupts), with each endpoint's last command (DEPCMD, 0x80c + 0x10 * n).
      unsigned before = Sdm845Dwc3Nub::gInterrupts, quiet = 0;
      for (unsigned s = 610; ; s += 10) {
        IOSleep(10000);
        const unsigned now = Sdm845Dwc3Nub::gInterrupts;
        quiet = now == before ? quiet + 1 : 0;
        before = now;
        if (s % 60 != 0 && quiet != 3) continue;
        IOLog("s9usb: t%us: dctl %#x dsts %#x gevntcount %#x dalepena %#x irqs %u, quiet %u s; smmu fsr %#x; depcmd %#x %#x %#x %#x %#x %#x\n",
              s, window.va[0x704 / 4], window.va[0x70c / 4], window.va[0x40c / 4], window.va[0x720 / 4], now, quiet * 10, smmuFault(),
              window.va[0x80c / 4], window.va[0x81c / 4], window.va[0x82c / 4], window.va[0x83c / 4], window.va[0x84c / 4], window.va[0x85c / 4]);
      }
    }
  }
  thread_terminate(current_thread());
}
}  // namespace

extern "C" void native_s9_usb_start(void)
{
  unsigned mode = 0;
  if (!PE_parse_boot_argn("s9usb", &mode, sizeof mode) || !mode) return;
  thread_t thread = nullptr;
  const kern_return_t started = kernel_thread_start(worker, nullptr, &thread);
  IOLog("s9usb: start: mode %u, worker thread %d\n", mode, started);
  if (started == KERN_SUCCESS) thread_deallocate(thread);
}
