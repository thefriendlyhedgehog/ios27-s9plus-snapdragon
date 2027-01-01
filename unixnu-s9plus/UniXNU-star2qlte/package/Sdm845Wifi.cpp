// SPDX-License-Identifier: BSD-2-Clause-Patent
// Wi-Fi on the S9+ for iOS, stage by stage (s9wifi=<stage>, off by default). The radio is a Murata module with a Broadcom BCM4361
// (PCIe 14e4:441f) on SDM845's PCIe0; UEFI leaves PCIe alone, so this brings the root complex up itself. Lines start "s9wifi:".
//
// - s9wifi=1, read only: what the firmware leaves. The PCIe0 and PHY GDSCs, the branch clocks, the block resets and the pins; PARF,
//   the PHY and the DBI only when their domain and clocks show on (an unclocked read can hang the bus).
// - s9wifi=2: power and link. WL_REG_ON (GPIO 99) high and Samsung's 200 ms; the GDSC, the clocks and the resets (gcc-sdm845.c);
//   PARF as pcie-qcom.c's qcom_pcie_init_2_7_0 sets it; the QMP v3 PHY from the sequence in Lineage's own device tree
//   (qcom,phy-sequence of qcom,pcie@0x1c00000, 88 writes, read 2026-11-21); the root port; PERST# released; the LTSSM; then the
//   endpoint's vendor/device through an outbound iATU region of type CFG0.
// - s9wifi=3: also the endpoint's BARs in PCIe0's memory window (0x60300000, 13 MiB, CPU and PCI addresses the same), memory space
//   on, and BAR0's backplane window (config 0x80, brcmfmac's BRCMF_PCIE_BAR0_WINDOW) at ChipCommon (0x18000000): the chip ID.
// - s9wifi=4: also the firmware (milestone 1): the cores from ChipCommon's EROM, the ARM CR4 halted and D11 reset, Samsung's image
//   and NVRAM (/private/var/s9dev/firmware/, made by scripts/make-wifi-fw.py and put by data-put.sh) written into TCM through BAR2,
//   the CR4 started at the image's reset vector, and the shared-area address it leaves in RAM's last word; then the shared area's
//   flags and the firmware's own console, with MAC-like words masked.
// - s9wifi=5: also msgbuf (milestone 2): PCIe0's SMMU stream on an identity bank, the five common rings and the control buffers in
//   uncached DMA memory, indices in TCM, polled (no interrupts); then ioctls ("ver", the CLM blob, WLC_UP, the event mask) and an
//   escan whose results are counted (networks, bands, hidden), never named.
// - s9wifi=6: also the join (milestone 3), from /private/var/s9dev/etc/wifi.conf (ssid=<hex>, pmk=<hex>; make-wifi-conf.py): WPA2-PSK
//   with CCMP, the 4-way handshake and group rekeys on the host, one TX flow ring and 256 RX buffers, DHCP in the driver, then the
//   Ethernet interface s9wl0 with the lease's address. Logged as states and counts only.
// - s9wifi=7: the station iOS drives (2026-12-21). Sdm845WifiNet.cpp gives iOS en0 and the Apple80211 requests; wifid and Settings
//   switch the radio, scan, join (WPA2-PSK with CCMP, or open) and leave. No wifi.conf: the key is the one typed in Settings. iOS's own
//   DHCP client configures en0. See "Stage 7" below.
//
// Facts (2026-11-21): Lineage's live DT (reg: parf 0x1c00000, phy 0x1c06000, dm_core 0x60000000 (0xf1d), elbi 0x60000f20,
// conf 0x60100000, io 0x60200000, bars 0x60300000; perst-gpio 35, wake-gpio 37; phy-status-offset 0x974, PHYSTATUS bit 6; SMMU SID
// base 0x1c10; vreg-0.9 = L1A 0.88 V and vreg-1.8 = L26A 1.2 V, the UFS PHY's rails, so already on); Linux's star2qlte patch 0006
// (WL_REG_ON 99, CLKREQ# 36); pinctrl-sdm845.c (35-37 in the SOUTH tile, 99 NORTH); gcc-sdm845.c; pcie-qcom.c; phy-qcom-qmp-pcie.c;
// pcie-designware.h (the viewport iATU of DWC 4.x).
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <sys/fcntl.h>
#include <sys/vnode.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/sockio.h>
#include <sys/kpi_socket.h>
#include <sys/kpi_mbuf.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_types.h>
#include <net/if_ether.h>
#include <net/kpi_interface.h>
#include <netinet/in.h>
#include <libkern/crypto/sha1.h>
#include <libkern/crypto/aes.h>
#include <IOKit/IORegistryEntry.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <libkern/c++/OSData.h>
#include "S9Wifi.h"
#include "S9Dark.h"

extern "C" void native_s9_ufs_log_flush(void);   // Sdm845UfsProbe.cpp
extern "C" void native_s9_wifi_start(void);

namespace {

constexpr uint64_t kGcc = 0x00100000, kGccSize = 0x1f0000;
constexpr uint64_t kTlmmNorth = 0x03900000, kTlmmSouth = 0x03d00000;
constexpr uint64_t kParf = 0x01c00000, kParfSize = 0x2000;
constexpr uint64_t kPhy = 0x01c06000, kPhySize = 0x1000;
constexpr uint64_t kDbi = 0x60000000, kDbiSize = 0x1000;
constexpr uint64_t kConf = 0x60100000, kConfSize = 0x1000;
constexpr uint64_t kMem = 0x60300000, kMemSize = 0xd00000;

constexpr unsigned kPerst = 35, kClkReq = 36, kWake = 37, kWlRegOn = 99;

// gcc-sdm845.c
constexpr uint32_t kGdsc = 0x6b004, kTbuGdsc = 0x7d03c;    // pcie_0_gdsc; hlos1_vote_aggre_noc_mmu_pcie_tbu_gdsc
constexpr uint32_t kVote = 0x5200c;                         // slv_axi 0, mstr_axi 1, cfg_ahb 2, aux 3, pipe 4, slv_q2a 5
constexpr uint32_t kPcieBcr = 0x6b000, kPhyBcr = 0x6c01c, kComPhyBcr = 0x6f000;
constexpr uint32_t kAuxRcg = 0x6b028, kRefgenRcg = 0x6f014;
struct Branch { const char *name; uint32_t at; bool voted; };
const Branch kBranches[] = {
  {"slv_axi", 0x6b010, true}, {"mstr_axi", 0x6b014, true}, {"cfg_ahb", 0x6b018, true}, {"aux", 0x6b01c, true},
  {"slv_q2a", 0x6b00c, true}, {"clkref", 0x8c00c, false}, {"phy_aux", 0x6f004, false}, {"phy_refgen", 0x6f02c, false},
  {"tbu", 0x90014, false},
};

// pcie-qcom.c
constexpr uint32_t kParfSysCtrl = 0x00, kParfPmCtrl = 0x20, kParfPhyCtrl = 0x40, kParfDbiBase = 0x168, kParfMhiClkReset = 0x174;
constexpr uint32_t kParfAxiHaltV2 = 0x1a8, kParfLtssm = 0x1b0, kParfDeviceType = 0x1000;

// QMP v3 PCS inside the PHY's window (the DT's sequence writes serdes at 0, tx 0x200, rx 0x400, pcs 0x800, pcs_misc 0x600)
constexpr uint32_t kPcsSwReset = 0x800, kPcsPowerDown = 0x804, kPcsStart = 0x808, kPcsStatus = 0x974;
// Lineage's qcom,phy-sequence (offset, value; every delay is 0)
const uint16_t kPhySeq[][2] = {
  {0x804, 0x01}, {0x034, 0x14}, {0x138, 0x30}, {0x048, 0x07}, {0x15c, 0x06}, {0x090, 0x01}, {0x088, 0x20}, {0x0f0, 0x00},
  {0x0f8, 0x01}, {0x0f4, 0xc9}, {0x11c, 0xff}, {0x120, 0x3f}, {0x164, 0x01}, {0x154, 0x00}, {0x148, 0x0a}, {0x05c, 0x19},
  {0x038, 0x90}, {0x0b0, 0x82}, {0x0c0, 0x02}, {0x0bc, 0xea}, {0x0b8, 0xab}, {0x0a0, 0x00}, {0x09c, 0x0d}, {0x098, 0x04},
  {0x13c, 0x00}, {0x060, 0x06}, {0x068, 0x16}, {0x070, 0x36}, {0x184, 0x01}, {0x138, 0x33}, {0x03c, 0x02}, {0x040, 0x06},
  {0x080, 0x04}, {0x0dc, 0x00}, {0x0d8, 0x3f}, {0x00c, 0x09}, {0x010, 0x01}, {0x01c, 0x40}, {0x020, 0x01}, {0x014, 0x02},
  {0x018, 0x00}, {0x024, 0x7e}, {0x028, 0x15}, {0x244, 0x02}, {0x2a4, 0x12}, {0x260, 0x10}, {0x28c, 0x06}, {0x504, 0x03},
  {0x500, 0x10}, {0x50c, 0x14}, {0x4d4, 0x0e}, {0x4d8, 0x04}, {0x4dc, 0x1a}, {0x434, 0x4b}, {0x414, 0x04}, {0x40c, 0x04},
  {0x4f8, 0x71}, {0x564, 0x59}, {0x568, 0x59}, {0x4fc, 0x80}, {0x51c, 0x40}, {0x444, 0x71}, {0x43c, 0x40}, {0x854, 0x04},
  {0x62c, 0x52}, {0x654, 0x10}, {0x65c, 0x1a}, {0x660, 0x06}, {0x8c8, 0x83}, {0x8cc, 0x09}, {0x8d0, 0xa2}, {0x8d4, 0x40},
  {0x8c4, 0x02}, {0x9ac, 0x00}, {0x8a0, 0x01}, {0x9e0, 0x00}, {0x9dc, 0x20}, {0x9a8, 0x00}, {0x8a4, 0x01}, {0x8a8, 0x73},
  {0x9d8, 0xbb}, {0x9b0, 0x03}, {0xa0c, 0x0d}, {0x86c, 0x00}, {0x644, 0x00}, {0x804, 0x03}, {0x800, 0x00}, {0x808, 0x03},
};

// pcie-designware.h: the root port's DBI
constexpr uint32_t kPortDebug0 = 0x728, kPortDebug1 = 0x72c, kMiscCtrl1 = 0x8bc;
constexpr uint32_t kAtuViewport = 0x900, kAtuCr1 = 0x904, kAtuCr2 = 0x908, kAtuLowerBase = 0x90c, kAtuUpperBase = 0x910;
constexpr uint32_t kAtuLimit = 0x914, kAtuLowerTarget = 0x918, kAtuUpperTarget = 0x91c;
constexpr uint32_t kAtuTypeMem = 0, kAtuTypeCfg0 = 4, kAtuEnable = 1u << 31;

struct Map {
  IOMemoryMap *keep = nullptr;
  uintptr_t va = 0;
  bool open(uint64_t phys, uint64_t length)
  {
    IODeviceMemory *memory = IODeviceMemory::withRange(phys, length);
    if (!memory) return false;
    keep = memory->map(kIOMapInhibitCache);
    memory->release();
    va = keep ? keep->getVirtualAddress() : 0;
    return va != 0;
  }
  uint32_t rd(uint32_t o) const { return *reinterpret_cast<volatile uint32_t *>(va + o); }
  void wr(uint32_t o, uint32_t v) const
  {
    __asm__ volatile("dsb sy" ::: "memory");
    *reinterpret_cast<volatile uint32_t *>(va + o) = v;
    __asm__ volatile("dsb sy" ::: "memory");
  }
  void set(uint32_t o, uint32_t bits) const { wr(o, rd(o) | bits); }
  void clr(uint32_t o, uint32_t bits) const { wr(o, rd(o) & ~bits); }
};

Map gGcc, gNorth, gSouth, gParf, gPhy, gDbi, gConf, gMem, gTcm;
uint64_t gBar2, gBar2Size;

void spinUs(uint64_t us)
{
  uint64_t deadline;
  clock_interval_to_deadline((uint32_t) us, kMicrosecondScale, &deadline);
  while (mach_absolute_time() < deadline) __asm__ volatile("yield");
}

uint64_t nowUs()
{
  uint64_t ns;
  absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
  return ns / 1000;
}

// TLMM: CFG +0 (pull 1:0, function 5:2, drive 8:6, OE 9), IN_OUT +4 (in 0, out 1)
const Map &tile(unsigned pin) { return pin == kWlRegOn ? gNorth : gSouth; }
uint32_t pinOff(unsigned pin) { return pin == kWlRegOn ? 0 : 0x1000 * (pin - kPerst); }
uint32_t pinCfg(unsigned pin) { return tile(pin).rd(pinOff(pin)); }
uint32_t pinIo(unsigned pin) { return tile(pin).rd(pinOff(pin) + 4); }
void logPin(const char *when, unsigned pin, const char *name)
{
  const uint32_t c = pinCfg(pin), v = pinIo(pin);
  IOLog("s9wifi: %s: pin %u (%s) cfg %#x (func %u, pull %u, drive %u mA, oe %u) io %#x\n", when, pin, name, c, (c >> 2) & 15, c & 3,
        2 * (((c >> 6) & 7) + 1), (c >> 9) & 1, v);
}
// A GPIO output (function 0, 2 mA, no pull), its level set before the output is enabled
void pinOut(unsigned pin, bool high)
{
  const Map &t = tile(pin);
  t.wr(pinOff(pin) + 4, high ? 2 : 0);
  t.wr(pinOff(pin), 1u << 9);
}
void pinFunc(unsigned pin, unsigned func, unsigned pull) { tile(pin).wr(pinOff(pin), func << 2 | pull); }

bool clkOn(uint32_t cbcr) { return !(cbcr & 0x80000000u); }

void logGcc(const char *when)
{
  IOLog("s9wifi: %s: gdsc %#x (%s) tbu gdsc %#x, vote %#x, bcr pcie %#x phy %#x com %#x, aux rcg %#x/%#x refgen rcg %#x/%#x\n", when,
        gGcc.rd(kGdsc), (gGcc.rd(kGdsc) >> 31) ? "on" : "off", gGcc.rd(kTbuGdsc), gGcc.rd(kVote), gGcc.rd(kPcieBcr), gGcc.rd(kPhyBcr),
        gGcc.rd(kComPhyBcr), gGcc.rd(kAuxRcg), gGcc.rd(kAuxRcg + 4), gGcc.rd(kRefgenRcg), gGcc.rd(kRefgenRcg + 4));
  char line[256];
  size_t n = 0;
  for (const Branch &b : kBranches)
    n += (size_t) snprintf(line + n, sizeof line - n, " %s %#x", b.name, gGcc.rd(b.at));
  IOLog("s9wifi: %s: branches%s\n", when, line);
}

bool blocksReadable()
{
  return (gGcc.rd(kGdsc) >> 31) && clkOn(gGcc.rd(0x6b018)) && clkOn(gGcc.rd(0x6f004));
}

void logBlocks(const char *when)
{
  if (!blocksReadable()) {
    IOLog("s9wifi: %s: PARF/PHY/DBI not read (domain or cfg_ahb/phy_aux off)\n", when);
    return;
  }
  IOLog("s9wifi: %s: parf sys %#x pm %#x phy %#x dbi_base %#x mhi %#x halt %#x ltssm %#x type %#x\n", when, gParf.rd(kParfSysCtrl),
        gParf.rd(kParfPmCtrl), gParf.rd(kParfPhyCtrl), gParf.rd(kParfDbiBase), gParf.rd(kParfMhiClkReset), gParf.rd(kParfAxiHaltV2),
        gParf.rd(kParfLtssm), gParf.rd(kParfDeviceType));
  IOLog("s9wifi: %s: phy pcs sw_reset %#x powerdown %#x start %#x status %#x\n", when, gPhy.rd(kPcsSwReset), gPhy.rd(kPcsPowerDown),
        gPhy.rd(kPcsStart), gPhy.rd(kPcsStatus));
}

void logDbi(const char *when)
{
  IOLog("s9wifi: %s: rp id %#x cmd %#x class %#x bus %#x mem %#x linkcap %#x linksta %#x debug0 %#x debug1 %#x (ltssm %#x, up %u)\n",
        when, gDbi.rd(0x0), gDbi.rd(0x4), gDbi.rd(0x8), gDbi.rd(0x18), gDbi.rd(0x20), gDbi.rd(0x7c), gDbi.rd(0x80), gDbi.rd(kPortDebug0),
        gDbi.rd(kPortDebug1), gDbi.rd(kPortDebug0) & 0x3f, (gDbi.rd(kPortDebug1) >> 4) & 1);
}

// Turns the clocks on: a voted branch through the vote register, the others through their CBCR's enable bit. Returns the off mask.
uint32_t clocksOn()
{
  // aux_clk_src: 19.2 MHz from TCXO (source 0, no divider); refgen_clk_src: 100 MHz from GPLL0 main (source 1, divide 6: 2*6-1)
  gGcc.wr(kAuxRcg + 4, 0);
  gGcc.set(kAuxRcg, 1);
  gGcc.wr(kRefgenRcg + 4, 1u << 8 | 11);
  gGcc.set(kRefgenRcg, 1);
  for (int i = 0; i < 100 && (gGcc.rd(kAuxRcg) & 1 || gGcc.rd(kRefgenRcg) & 1); i++) spinUs(10);
  gGcc.set(kVote, 0x3f);   // slv_axi, mstr_axi, cfg_ahb, aux, pipe, slv_q2a
  for (const Branch &b : kBranches)
    if (!b.voted) gGcc.set(b.at, 1);
  uint32_t off = 0;
  for (int tries = 0; tries < 200; tries++) {
    off = 0;
    for (unsigned i = 0; i < sizeof kBranches / sizeof kBranches[0]; i++)
      if (!clkOn(gGcc.rd(kBranches[i].at))) off |= 1u << i;
    if (!off) break;
    spinUs(10);
  }
  return off;
}

void pulseReset(uint32_t bcr)
{
  gGcc.set(bcr, 1);
  spinUs(1000);
  gGcc.clr(bcr, 1);
  spinUs(1000);
}

void atu(unsigned index, uint32_t type, uint64_t base, uint64_t size, uint64_t target)
{
  gDbi.wr(kAtuViewport, index);   // outbound
  gDbi.wr(kAtuLowerBase, (uint32_t) base);
  gDbi.wr(kAtuUpperBase, (uint32_t) (base >> 32));
  gDbi.wr(kAtuLimit, (uint32_t) (base + size - 1));
  gDbi.wr(kAtuLowerTarget, (uint32_t) target);
  gDbi.wr(kAtuUpperTarget, (uint32_t) (target >> 32));
  gDbi.wr(kAtuCr1, type);
  gDbi.wr(kAtuCr2, kAtuEnable);
  for (int i = 0; i < 5 && !(gDbi.rd(kAtuCr2) & kAtuEnable); i++) spinUs(10);
}

// Stage 2. Returns the endpoint's vendor/device, or 0.
uint32_t linkUp()
{
  const uint64_t t0 = nowUs();
  // Pins: PERST# low, WAKE# in with a pull-up, CLKREQ# to pci_e0 (function 1) with a pull-up, then WL_REG_ON high
  pinOut(kPerst, false);
  pinFunc(kWake, 0, 3);
  pinFunc(kClkReq, 1, 3);
  pinOut(kWlRegOn, true);
  IOSleep(200);
  logPin("power", kWlRegOn, "WL_REG_ON");
  // The domains
  gGcc.clr(kGdsc, 1);       // SW_COLLAPSE
  gGcc.clr(kTbuGdsc, 1);
  for (int i = 0; i < 100 && !(gGcc.rd(kGdsc) >> 31); i++) spinUs(10);
  if (!(gGcc.rd(kGdsc) >> 31)) {
    logGcc("gdsc stuck");
    return 0;
  }
  const uint32_t off = clocksOn();
  logGcc("clocks");
  if (off) {
    IOLog("s9wifi: clocks still off: mask %#x\n", off);
    return 0;
  }
  // Resets (the controller; the PHY's and the common PHY's, as qmp_pcie_init does)
  pulseReset(kPcieBcr);
  pulseReset(kPhyBcr);
  pulseReset(kComPhyBcr);
  // PARF: qcom_pcie_init_2_7_0
  gParf.wr(kParfDeviceType, 4);            // RC
  gParf.clr(kParfPhyCtrl, 1);              // PHY_TEST_PWR_DOWN
  gParf.wr(kParfDbiBase, 0);
  gParf.clr(kParfSysCtrl, 1u << 29);       // MAC_PHY_POWERDOWN_IN_P2_D_MUX_EN
  gParf.set(kParfMhiClkReset, 1u << 4);    // BYPASS
  gParf.set(kParfPmCtrl, 1u << 5);         // REQ_NOT_ENTR_L1: no L1 yet
  gParf.set(kParfAxiHaltV2, 1u << 31);
  // The PHY: power down set, the sequence (it ends with power up, SW_RESET released and SERDES/PCS start), then PHYSTATUS clear
  gPhy.set(kPcsPowerDown, 3);
  for (const auto &w : kPhySeq) gPhy.wr(w[0], w[1]);
  spinUs(1000);
  int polls = 0;
  while (polls < 1000 && (gPhy.rd(kPcsStatus) & (1u << 6))) { spinUs(10); polls++; }
  IOLog("s9wifi: phy: status %#x after %d polls, powerdown %#x start %#x; pipe %#x\n", gPhy.rd(kPcsStatus), polls,
        gPhy.rd(kPcsPowerDown), gPhy.rd(kPcsStart), gGcc.rd(0x6b020));
  if (gPhy.rd(kPcsStatus) & (1u << 6)) {
    IOLog("s9wifi: phy didn't come up\n");
    return 0;
  }
  // The root port
  logDbi("before setup");
  gDbi.set(kMiscCtrl1, 1);                         // DBI_RO_WR_EN
  gDbi.wr(0x18, 0x00010100);                       // primary 0, secondary 1, subordinate 1
  gDbi.wr(0x20, (uint32_t) ((kMem >> 16) & 0xfff0) | (uint32_t) (((kMem + kMemSize - 1) >> 16) & 0xfff0) << 16);
  gDbi.wr(0x24, 0x0000fff0);                       // no prefetchable window
  gDbi.wr(0x4, gDbi.rd(0x4) | 0x6);                // memory, bus master
  gDbi.clr(kMiscCtrl1, 1);
  if (gDbi.rd(kAtuViewport) == 0xffffffffu) {
    IOLog("s9wifi: no iATU viewport (unrolled iATU?), stopping\n");
    return 0;
  }
  atu(0, kAtuTypeCfg0, kConf, 0x100000, 1u << 24);   // bus 1, device 0
  atu(1, kAtuTypeMem, kMem, kMemSize, kMem);
  // PERST# released 100 ms after power (PCIE_T_PVPERL_MS), then the LTSSM
  IOSleep(100);
  pinOut(kPerst, true);
  spinUs(1000);
  logPin("perst", kPerst, "PERST#");
  gParf.set(kParfLtssm, 1u << 8);
  const uint64_t ltssm = nowUs();
  uint32_t d1 = 0;
  while (nowUs() - ltssm < 1000000) {
    d1 = gDbi.rd(kPortDebug1);
    if ((d1 & (1u << 4)) && !(d1 & (1u << 29))) break;
    IOSleep(1);
  }
  const uint64_t linkUs = nowUs() - ltssm;
  logDbi("link");
  if (!(d1 & (1u << 4))) {
    IOLog("s9wifi: no link after %llu ms\n", linkUs / 1000);
    return 0;
  }
  const uint32_t sta = gDbi.rd(0x80) >> 16;
  IOSleep(100);   // the endpoint's own start (PCIe: 100 ms after the link before configuration requests)
  const uint32_t id = gConf.rd(0);
  IOLog("s9wifi: link up in %llu ms (gen %u x%u), %llu ms after power; endpoint %#x, class %#x, header %#x\n", linkUs / 1000,
        sta & 0xf, (sta >> 4) & 0x3f, (nowUs() - t0) / 1000, id, gConf.rd(8), gConf.rd(0xc));
  return id;
}

// Stage 3: BARs and the chip ID through BAR0's backplane window
void bars()
{
  uint64_t next = kMem;
  uint64_t bar0 = 0;
  for (unsigned i = 0; i < 6; i++) {
    const uint32_t at = 0x10 + 4 * i, old = gConf.rd(at);
    if (old & 1) { IOLog("s9wifi: bar%u io %#x, skipped\n", i, old); continue; }
    const bool is64 = ((old >> 1) & 3) == 2;
    gConf.wr(at, 0xffffffffu);
    uint64_t mask = gConf.rd(at) & ~0xfull;
    if (is64) {
      gConf.wr(at + 4, 0xffffffffu);
      mask |= (uint64_t) gConf.rd(at + 4) << 32;
    } else {
      mask |= 0xffffffff00000000ull;
    }
    if (!(mask & 0xffffffffull)) { gConf.wr(at, old); if (is64) i++; continue; }
    const uint64_t size = ~mask + 1;
    next = (next + size - 1) & ~(size - 1);
    if (next + size > kMem + kMemSize) {
      IOLog("s9wifi: bar%u %#llx bytes doesn't fit\n", i, size);
      gConf.wr(at, old);
      if (is64) i++;
      continue;
    }
    gConf.wr(at, (uint32_t) next | (old & 0xf));
    if (is64) gConf.wr(at + 4, (uint32_t) (next >> 32));
    IOLog("s9wifi: bar%u %s %#llx bytes at %#llx (read back %#x)\n", i, is64 ? "64-bit" : "32-bit", size, next, gConf.rd(at));
    if (i == 0) bar0 = next;
    if (i == 2) { gBar2 = next; gBar2Size = size; }
    next += size;
    if (is64) i++;
  }
  gConf.wr(0x4, gConf.rd(0x4) | 0x6);   // memory, bus master
  if (!bar0 || !gMem.open(bar0, 0x1000)) {
    IOLog("s9wifi: no BAR0\n");
    return;
  }
  gConf.wr(0x80, 0x18000000);           // BRCMF_PCIE_BAR0_WINDOW: ChipCommon
  const uint32_t window = gConf.rd(0x80), chip = gMem.rd(0);
  IOLog("s9wifi: bar0 window %#x; chipcommon id %#x (chip %#x rev %u, package %u, %u cores?) caps %#x\n", window, chip, chip & 0xffff,
        (chip >> 16) & 0xf, (chip >> 20) & 0xf, (chip >> 24) & 0xf, gMem.rd(4));
}


// Stage 4: the firmware (brcmfmac chip.c and pcie.c). Backplane addresses through BAR0's 4 KiB window; TCM through BAR2, whose
// offsets are backplane addresses.
uint32_t gWindow = ~0u;
void window(uint32_t addr)
{
  if ((addr & ~0xfffu) != gWindow) {
    gWindow = addr & ~0xfffu;
    gConf.wr(0x80, gWindow);
  }
}
uint32_t bpRd(uint32_t addr) { window(addr); return gMem.rd(addr & 0xfff); }
void bpWr(uint32_t addr, uint32_t v) { window(addr); gMem.wr(addr & 0xfff, v); }

struct Core { uint32_t id, rev, base, wrap; };
Core gCores[24];
unsigned gNCores;
const Core *core(uint32_t id)
{
  for (unsigned i = 0; i < gNCores; i++)
    if (gCores[i].id == id) return &gCores[i];
  return nullptr;
}

// brcmf_chip_dmp_erom_scan / brcmf_chip_dmp_get_regaddr
constexpr uint32_t kDescValid = 1, kDescTypeMask = 0xe, kDescComponent = 0, kDescMaster = 2, kDescAddress = 4, kDescGt32 = 8,
                   kDescEot = 0xe;
uint32_t eromDesc(uint32_t &at, uint32_t *type)
{
  const uint32_t v = bpRd(at);
  at += 4;
  if (type) {
    *type = v & kDescTypeMask;
    if ((*type & ~kDescGt32) == kDescAddress) *type = kDescAddress;
  }
  return v;
}
// Returns false only when the table ends mid-component; a core may come back without a wrapper (then it isn't used)
bool eromRegs(uint32_t &at, uint32_t &base, uint32_t &wrap)
{
  base = wrap = 0;
  uint32_t type, wraptype;
  eromDesc(at, &type);
  if (type == kDescMaster) wraptype = 3;
  else if (type == kDescAddress) { at -= 4; wraptype = 2; }
  else { at -= 4; return false; }
  for (int guard = 0; guard < 64 && (!base || !wrap); guard++) {
    uint32_t d;
    do {
      d = eromDesc(at, &type);
      if (type == kDescEot) { at -= 4; return false; }
    } while (type != kDescAddress && type != kDescComponent);
    if (type == kDescComponent) { at -= 4; return true; }
    if (d & kDescGt32) eromDesc(at, nullptr);
    const uint32_t sz = (d >> 4) & 3;
    if (sz == 3) {
      const uint32_t szd = eromDesc(at, nullptr);
      if (szd & kDescGt32) eromDesc(at, nullptr);
    }
    if (sz != 0 && sz != 1) continue;
    const uint32_t stype = (d >> 6) & 3;   // DMP_SLAVE_TYPE (0 slave, 1 bridge, 2 swrap, 3 mwrap); bits 11:8 are the port
    if (!base && stype == 0) base = d & 0xfffff000u;
    if (!wrap && stype == wraptype) wrap = d & 0xfffff000u;
  }
  return true;
}
void eromScan()
{
  uint32_t at = bpRd(0x180000fc);
  const uint32_t first = at;
  IOLog("s9wifi: erom words %#x %#x %#x %#x %#x %#x %#x %#x\n", bpRd(at), bpRd(at + 4), bpRd(at + 8), bpRd(at + 12), bpRd(at + 16),
        bpRd(at + 20), bpRd(at + 24), bpRd(at + 28));
  gNCores = 0;
  for (int guard = 0; guard < 512 && gNCores < 24 && at - first < 0x1000; guard++) {
    uint32_t type;
    uint32_t v = eromDesc(at, &type);
    if (type == kDescEot && (v & kDescValid)) break;
    if (!(v & kDescValid) || type != kDescComponent) continue;
    const uint32_t id = (v >> 8) & 0xfff;
    v = eromDesc(at, &type);
    if (type != kDescComponent) break;
    const uint32_t nmw = (v >> 14) & 0x1f, nsw = (v >> 19) & 0x1f, rev = v >> 24;
    if (nmw + nsw == 0 && id != 0x827 && id != 0x845) continue;   // PMU and GCI have none but are kept
    uint32_t base, wrap;
    if (!eromRegs(at, base, wrap)) continue;
    gCores[gNCores++] = {id, rev, base, wrap};
  }
  char line[400];
  size_t n = 0;
  for (unsigned i = 0; i < gNCores && n < sizeof line - 32; i++)
    n += (size_t) snprintf(line + n, sizeof line - n, " %#x/%u@%#x/%#x", gCores[i].id, gCores[i].rev, gCores[i].base, gCores[i].wrap);
  IOLog("s9wifi: erom at %#x: %u cores:%s\n", first, gNCores, line);
}

// brcmf_chip_ai_coredisable / brcmf_chip_ai_resetcore: the wrapper's IOCTL (0x408) and RESET_CTL (0x800)
constexpr uint32_t kIoctl = 0x408, kResetCtl = 0x800, kIoctlClk = 1, kIoctlFgc = 2;
void coreReset(const Core &c, uint32_t prereset, uint32_t reset, uint32_t postreset)
{
  if (!(bpRd(c.wrap + kResetCtl) & 1)) {
    bpWr(c.wrap + kIoctl, prereset | kIoctlFgc | kIoctlClk);
    (void) bpRd(c.wrap + kIoctl);
    bpWr(c.wrap + kResetCtl, 1);
    spinUs(20);
    for (int i = 0; i < 300 && bpRd(c.wrap + kResetCtl) != 1; i++) spinUs(1);
  }
  bpWr(c.wrap + kIoctl, reset | kIoctlFgc | kIoctlClk);
  (void) bpRd(c.wrap + kIoctl);
  for (int i = 0; i < 50 && (bpRd(c.wrap + kResetCtl) & 1); i++) {
    bpWr(c.wrap + kResetCtl, 0);
    spinUs(50);
  }
  bpWr(c.wrap + kIoctl, postreset | kIoctlClk);
  (void) bpRd(c.wrap + kIoctl);
}

int readFile(const char *path, uint8_t **data, size_t *size)
{
  *data = nullptr;
  *size = 0;
  vfs_context_t ctx = vfs_context_create(nullptr);
  if (!ctx) return ENOMEM;
  vnode_t vp = nullptr;
  int error = vnode_open(path, FREAD, 0, 0, &vp, ctx);
  uint8_t *buffer = nullptr;
  size_t length = 0;
  if (!error) {
    struct vnode_attr va;
    VATTR_INIT(&va);
    VATTR_WANTED(&va, va_data_size);
    error = vnode_getattr(vp, &va, ctx);
    if (!error && (vnode_vtype(vp) != VREG || !va.va_data_size || va.va_data_size > 4u * 1024 * 1024)) error = EINVAL;
    if (!error) {
      length = (size_t) va.va_data_size;
      buffer = static_cast<uint8_t *>(IOMallocData(length));
      if (!buffer) error = ENOMEM;
      else {
        int resid = 0;
        error = vn_rdwr(UIO_READ, vp, (caddr_t) buffer, (int) length, 0, UIO_SYSSPACE, IO_NOAUTH, vfs_context_ucred(ctx), &resid,
                        vfs_context_proc(ctx));
        if (!error && resid) error = EIO;
      }
    }
    vnode_close(vp, FREAD, ctx);
  }
  vfs_context_rele(ctx);
  if (error) {
    if (buffer) IOFreeData(buffer, length);
    return error;
  }
  *data = buffer;
  *size = length;
  return 0;
}

void tcmCopy(uint32_t at, const uint8_t *src, size_t len)
{
  size_t i = 0;
  for (; i + 4 <= len; i += 4) {
    uint32_t w;
    memcpy(&w, src + i, 4);
    *reinterpret_cast<volatile uint32_t *>(gTcm.va + at + i) = w;
  }
  if (i < len) {
    uint32_t w = 0;
    memcpy(&w, src + i, len - i);
    *reinterpret_cast<volatile uint32_t *>(gTcm.va + at + i) = w;
  }
  __asm__ volatile("dsb sy" ::: "memory");
}
uint32_t tcmRd(uint32_t at) { return *reinterpret_cast<volatile uint32_t *>(gTcm.va + at); }

// The firmware console (shared +20 -> console; +8 buffer, +12 size, +16 write index), with anything that looks like a MAC
// address masked: every word holding two or more ':' has its characters replaced
void logConsole(uint32_t shared, unsigned maxLines)
{
  const uint32_t con = tcmRd(shared + 20);
  if (con < 0x170000 || con >= gBar2Size) { IOLog("s9wifi: console at %#x: out of range\n", con); return; }
  const uint32_t buf = tcmRd(con + 8), size = tcmRd(con + 12), idx = tcmRd(con + 16);
  IOLog("s9wifi: console %#x: buffer %#x, %u bytes, write index %u\n", con, buf, size, idx);
  if (buf < 0x170000 || buf >= gBar2Size || !size || size > 0x10000 || size > gBar2Size - buf || idx > size) return;
  char *text = static_cast<char *>(IOMallocData(size + 1));
  if (!text) return;
  for (uint32_t i = 0; i < size; i++) {
    const char c = (char) ((tcmRd(buf + (i & ~3u)) >> (8 * (i & 3))) & 0xff);
    text[i] = (c == '\n' || (c >= 32 && c < 127)) ? c : (c ? '.' : '\n');
  }
  text[size] = 0;
  for (uint32_t i = 0; i < size;) {
    uint32_t j = i;
    unsigned colons = 0;
    while (j < size && text[j] != ' ' && text[j] != '\n') colons += text[j++] == ':';
    if (colons >= 2) for (uint32_t k = i; k < j; k++) if (text[k] != ':') text[k] = 'x';
    i = j + 1;
  }
  // From the write index on is the oldest text: the newest maxLines lines, oldest first
  unsigned total = 0;
  for (int round = 0; round < 2; round++) {
    unsigned lines = 0;
    for (uint32_t pass = 0, i = idx; pass < size;) {
      char line[160];
      unsigned n = 0;
      while (pass < size && text[i] != '\n' && n < sizeof line - 1) { line[n++] = text[i]; i = (i + 1) % size; pass++; }
      while (pass < size && text[i] == '\n') { i = (i + 1) % size; pass++; }
      line[n] = 0;
      if (!n) continue;
      if (round == 1 && lines + maxLines >= total) IOLog("s9wifi: fw: %s\n", line);
      lines++;
    }
    total = lines;
  }
  IOFreeData(text, size + 1);
}

uint32_t gShared, gRamSize;
const struct Core *gPcie2;
constexpr const char *kFwPath = "/private/var/s9dev/firmware/brcmfmac4361-pcie.bin";
constexpr const char *kNvramPath = "/private/var/s9dev/firmware/brcmfmac4361-pcie.nvram";
constexpr uint32_t kCoreArmCr4 = 0x83e, kCoreD11 = 0x812, kCorePcie2 = 0x83c, kRamBase = 0x170000;

void firmware()
{
  if (!gBar2 || !gTcm.open(gBar2, gBar2Size)) { IOLog("s9wifi: no BAR2 (TCM) mapping\n"); return; }
  eromScan();
  const Core *cr4 = core(kCoreArmCr4), *d11 = core(kCoreD11), *pcie2 = core(kCorePcie2);
  if (!cr4 || !cr4->wrap) { IOLog("s9wifi: no ARM CR4 core (or no wrapper)\n"); return; }
  if (d11 && !d11->wrap) d11 = nullptr;
  IOLog("s9wifi: cr4 rev %u base %#x wrap %#x (ioctl %#x reset %#x); d11 %#x; pcie2 %#x\n", cr4->rev, cr4->base, cr4->wrap,
        bpRd(cr4->wrap + kIoctl), bpRd(cr4->wrap + kResetCtl), d11 ? d11->base : 0, pcie2 ? pcie2->base : 0);
  // brcmf_chip_cr4_set_passive: the CR4 held in reset with CPUHALT, D11 reset with the PHY clock on
  coreReset(*cr4, 0x20, 0x20, 0x20);
  if (d11) coreReset(*d11, 0x8 | 0x4, 0x4, 0x4);
  // RAM size: brcmf_chip_tcm_ramsize (CAP +4: A and B bank counts; BANKIDX +0x40, BANKINFO +0x44: (size + 1) * 8 KiB)
  const uint32_t cap = bpRd(cr4->base + 4), banks = (cap & 0xf) + ((cap >> 4) & 0xf);
  uint32_t ramsize = 0;
  for (uint32_t b = 0; b < banks; b++) {
    bpWr(cr4->base + 0x40, b);
    ramsize += ((bpRd(cr4->base + 0x44) & 0x7f) + 1) * 8192;
  }
  IOLog("s9wifi: cr4 halted (ioctl %#x reset %#x), cap %#x, %u banks, ram %#x bytes at %#x\n", bpRd(cr4->wrap + kIoctl),
        bpRd(cr4->wrap + kResetCtl), cap, banks, ramsize, kRamBase);
  if (!ramsize || kRamBase + ramsize > gBar2Size) { IOLog("s9wifi: RAM doesn't fit BAR2\n"); return; }
  // The files, once Data is mounted (up to 4 minutes)
  uint8_t *fw = nullptr, *nv = nullptr;
  size_t fwLen = 0, nvLen = 0;
  int error = ENOENT;
  for (int i = 0; i < 120; i++) {
    if (!(error = readFile(kFwPath, &fw, &fwLen))) break;
    IOSleep(2000);
  }
  if (error) { IOLog("s9wifi: %s: %d\n", kFwPath, error); return; }
  if ((error = readFile(kNvramPath, &nv, &nvLen))) { IOLog("s9wifi: %s: %d\n", kNvramPath, error); IOFreeData(fw, fwLen); return; }
  IOLog("s9wifi: firmware %lu bytes, nvram %lu bytes (token %#x)\n", (unsigned long) fwLen, (unsigned long) nvLen,
        nvLen >= 4 ? *reinterpret_cast<uint32_t *>(nv + nvLen - 4) : 0);
  if (fwLen + nvLen + 4 > ramsize) { IOLog("s9wifi: firmware and nvram don't fit\n"); IOFreeData(fw, fwLen); IOFreeData(nv, nvLen); return; }
  // brcmf_pcie_download_fw_nvram: the image at the RAM base, the NVRAM ending at the top of RAM (its token the last word)
  const uint64_t t0 = nowUs();
  tcmCopy(kRamBase, fw, fwLen);
  bool same = true;
  for (size_t i = 0; i + 4 <= fwLen && same; i += 4096) same = tcmRd(kRamBase + (uint32_t) i) == *reinterpret_cast<uint32_t *>(fw + i);
  const uint32_t nvAt = kRamBase + ramsize - (uint32_t) nvLen;
  tcmCopy(nvAt, nv, nvLen);
  const uint32_t written = tcmRd(kRamBase + ramsize - 4);
  uint32_t rstvec;
  memcpy(&rstvec, fw, 4);
  IOLog("s9wifi: downloaded in %llu ms (read back %s), nvram at %#x, last word %#x, reset vector %#x\n", (nowUs() - t0) / 1000,
        same ? "ok" : "DIFFERENT", nvAt, written, rstvec);
  IOFreeData(fw, fwLen);
  IOFreeData(nv, nvLen);
  if (!same) return;
  // brcmf_pcie_buscore_activate: the reset vector at TCM 0, then the CR4 out of reset without CPUHALT
  *reinterpret_cast<volatile uint32_t *>(gTcm.va) = rstvec;
  __asm__ volatile("dsb sy" ::: "memory");
  coreReset(*cr4, 0x20, 0, 0);
  const uint64_t t1 = nowUs();
  uint32_t shared = written;
  while (nowUs() - t1 < 5000000 && shared == written) {
    IOSleep(50);
    shared = tcmRd(kRamBase + ramsize - 4);
  }
  if (shared == written) {
    IOLog("s9wifi: firmware didn't answer in 5 s (cr4 ioctl %#x reset %#x)\n", bpRd(cr4->wrap + kIoctl), bpRd(cr4->wrap + kResetCtl));
    return;
  }
  IOLog("s9wifi: firmware up in %llu ms: shared area at %#x\n", (nowUs() - t1) / 1000, shared);
  if (shared < kRamBase || shared + 64 > kRamBase + ramsize) { IOLog("s9wifi: shared address out of RAM\n"); return; }
  // brcmf_pcie_init_share_ram_info: flags (version in bits 0-7, 5..7 supported), console +20, max rx buf +34, rx data offset +36,
  // ring info +48
  const uint32_t flags = tcmRd(shared);
  IOLog("s9wifi: shared: flags %#x (protocol version %u), max rxbufpost %u, rx data offset %u, ring info %#x, dma scratch %#x\n",
        flags, flags & 0xff, tcmRd(shared + 32) >> 16, tcmRd(shared + 36), tcmRd(shared + 48), tcmRd(shared + 52));
  IOSleep(500);
  logConsole(shared, 40);
  gShared = shared;
  gRamSize = ramsize;
  gPcie2 = pcie2;
}

// Stage 5: msgbuf (brcmfmac msgbuf.c, pcie.c, msgbuf.h), polled, and a scan whose results are counted, never shown.
//
// DMA. The endpoint is bus 1 device 0 (RID 0x100), so its stream is 0x1c11 (Lineage's iommu-map: RID 0x100 -> 0x1c11, 16 RIDs from
// 0x1c10). Its group (an SMR matching it, or a new one with mask 0xf) is pointed at a bank of its own with an identity map of DRAM
// (as Sdm845Dwc3's smmuIdentity), Normal non-cacheable; the host buffers are mapped non-cacheable too, so no cache maintenance is needed.
constexpr uint64_t kSmmu = 0x15000000;
constexpr uint32_t kSid = 0x1c11;
Map gSmmu;
unsigned gBank = ~0u, gPages;
IOBufferMemoryDescriptor *gSmmuTable;
constexpr uint32_t kCbSctlr = 0x0, kCbTcr2 = 0x10, kCbTtbr0 = 0x20, kCbTtbr1 = 0x28, kCbTcr = 0x30, kCbMair0 = 0x38, kCbMair1 = 0x3c,
                   kCbFsr = 0x58, kCbFar = 0x60, kCbFsynr0 = 0x68, kCbTlbiAll = 0x618, kCbTlbSync = 0x7f0, kCbTlbStatus = 0x7f4;
uint32_t cbRd(uint32_t o) { return gSmmu.rd((gPages + gBank) * 4096 + o); }
void cbWr(uint32_t o, uint32_t v) { gSmmu.wr((gPages + gBank) * 4096 + o, v); }
bool smmuSetup()
{
  if (!gSmmu.open(kSmmu, 0x80000)) return false;
  const uint32_t cr0 = gSmmu.rd(0), idr0 = gSmmu.rd(0x20), idr1 = gSmmu.rd(0x24);
  const unsigned groups = idr0 & 255, banks = idr1 & 255;
  gPages = 1u << (((idr1 >> 28) & 7) + 1);
  if ((idr1 >> 31) || !groups || banks < 2 || (gPages + banks) * 4096u > 0x80000u) { IOLog("s9wifi: smmu: idr1 %#x\n", idr1); return false; }
  uint64_t used[4] = {};
  unsigned slot = ~0u, freeSlot = ~0u;
  for (unsigned i = 0; i < groups; ++i) {
    const uint32_t smr = gSmmu.rd(0x800 + 4 * i);
    if (!(smr & 0x80000000u)) { if (freeSlot == ~0u) freeSlot = i; continue; }
    const uint32_t s2cr = gSmmu.rd(0xc00 + 4 * i);
    if (((s2cr >> 16) & 3) == 0) used[(s2cr & 255) / 64] |= 1ull << ((s2cr & 255) % 64);
    if (((((smr & 0x7fff) ^ kSid) & ~((smr >> 16) & 0x7fff)) & 0x7fff) == 0) slot = i;
  }
  IOLog("s9wifi: smmu: cr0 %#x (usfcfg %u), %u groups, %u banks; sid %#x %s smr%u %#x s2cr %#x; first free smr %u\n", cr0, (cr0 >> 10) & 1,
        groups, banks, kSid, slot == ~0u ? "has no group," : "in", slot, slot == ~0u ? 0 : gSmmu.rd(0x800 + 4 * slot),
        slot == ~0u ? 0 : gSmmu.rd(0xc00 + 4 * slot), freeSlot);
  for (unsigned b = banks - 1; b-- > 2;) {
    if ((used[b / 64] >> (b % 64)) & 1) continue;
    if (gSmmu.rd((gPages + b) * 4096) & 1u) continue;
    gBank = b;
    break;
  }
  if (gBank == ~0u) { IOLog("s9wifi: smmu: no free bank\n"); return false; }
  gSmmuTable = IOBufferMemoryDescriptor::withOptions((IOOptionBits) kIODirectionInOut | (IOOptionBits) kIOMemoryPhysicallyContiguous,
                                                     4096, 4096);
  if (!gSmmuTable || gSmmuTable->prepare() != kIOReturnSuccess) return false;
  uint64_t *table = static_cast<uint64_t *>(gSmmuTable->getBytesNoCopy());
  bzero(table, 4096);
  // T0SZ 28: 64 GiB from a level 1 table, 1 GiB blocks from 2 GiB: AF, outer shareable, read/write, attribute 0 (non-cacheable)
  for (uint64_t i = 2; i < 64; ++i) table[i] = i << 30 | 1ull << 10 | 2ull << 8 | 1ull << 6 | 1ull;
  for (uintptr_t at = reinterpret_cast<uintptr_t>(table); at < reinterpret_cast<uintptr_t>(table) + 4096; at += 64)
    __asm__ volatile("dc civac, %0" :: "r"(at) : "memory");
  __asm__ volatile("dsb sy" ::: "memory");
  const uint64_t tablePa = gSmmuTable->getPhysicalSegment(0, nullptr, 0);
  gSmmu.wr(0x1800 + 4 * gBank, 1);                                   // CBA2R: AArch64
  gSmmu.wr(0x1000 + 4 * gBank, 1u << 16 | 0xfu << 12 | 3u << 8);     // CBAR: stage 1 with stage 2 bypass
  cbWr(kCbTcr2, 2u | 7u << 15);                                      // 40-bit output
  cbWr(kCbTcr, 28u | 1u << 8 | 1u << 10 | 3u << 12 | 1u << 23);      // walks cacheable inner shareable, 4 KiB, no TTBR1
  cbWr(kCbTtbr0, (uint32_t) tablePa); cbWr(kCbTtbr0 + 4, (uint32_t) (tablePa >> 32));
  cbWr(kCbTtbr1, 0); cbWr(kCbTtbr1 + 4, 0);
  cbWr(kCbMair0, 0x44); cbWr(kCbMair1, 0);                           // attribute 0: Normal non-cacheable
  cbWr(kCbTlbiAll, 0);
  cbWr(kCbTlbSync, 0);
  for (unsigned i = 0; i < 1000 && (cbRd(kCbTlbStatus) & 1u); ++i) spinUs(10);
  cbWr(kCbFsr, cbRd(kCbFsr));
  cbWr(kCbSctlr, 1u | 1u << 1 | 1u << 2 | 1u << 5 | 1u << 6 | 1u << 12);   // M, TRE, AFE, CFRE, CFIE, ASIDPNE
  if (slot == ~0u) {
    if (freeSlot == ~0u) { IOLog("s9wifi: smmu: no free smr\n"); return false; }
    slot = freeSlot;
    gSmmu.wr(0xc00 + 4 * slot, gBank);
    gSmmu.wr(0x800 + 4 * slot, 0x80000000u | 0xfu << 16 | (kSid & ~0xfu));
  } else {
    gSmmu.wr(0xc00 + 4 * slot, gBank);
  }
  const uint32_t smr = gSmmu.rd(0x800 + 4 * slot), s2cr = gSmmu.rd(0xc00 + 4 * slot);
  IOLog("s9wifi: smmu: smr%u %#x s2cr %#x, cb%u sctlr %#x, table %#llx\n", slot, smr, s2cr, gBank, cbRd(kCbSctlr), tablePa);
  return (smr & 0x80000000u) && (s2cr & 255) == gBank && ((s2cr >> 16) & 3) == 0 && (cbRd(kCbSctlr) & 1u);
}
void smmuLog(const char *when)
{
  if (gBank == ~0u) return;
  IOLog("s9wifi: smmu %s: cb%u fsr %#x far %#x%08x fsynr0 %#x\n", when, gBank, cbRd(kCbFsr), cbRd(kCbFar + 4), cbRd(kCbFar), cbRd(kCbFsynr0));
}

// Host DMA memory, Normal non-cacheable (write-combined): wifi5 used kIOMapInhibitCache, which is Device memory on arm64, and
// bzero's DC ZVA there took an alignment fault ("Unaligned kernel data abort")
struct Dma {
  IOBufferMemoryDescriptor *md = nullptr;
  uint8_t *va = nullptr;
  uint64_t pa = 0;
  bool alloc(size_t len)
  {
    md = IOBufferMemoryDescriptor::withOptions((IOOptionBits) kIODirectionInOut | (IOOptionBits) kIOMemoryPhysicallyContiguous |
                                               (IOOptionBits) kIOMapWriteCombineCache, len, 4096);
    if (!md || md->prepare() != kIOReturnSuccess) return false;
    va = static_cast<uint8_t *>(md->getBytesNoCopy());
    pa = md->getPhysicalSegment(0, nullptr, 0);
    bzero(va, len);
    __asm__ volatile("dsb sy" ::: "memory");
    return va && pa;
  }
};

// The common rings: H2D control submit (0), RX post (1); D2H control complete (2), TX complete (3), RX complete (4); v7 sizes
struct Ring { uint32_t mem, widx, ridx; uint16_t max, size, w, r; Dma dma; };
Ring gRing[5];
const uint16_t kRingMax[5] = {64, 1024, 64, 1024, 1024}, kRingSize[5] = {40, 32, 24, 24, 40};
uint16_t tcm16(uint32_t at) { return (uint16_t) (tcmRd(at & ~3u) >> (8 * (at & 2))); }
void tcmWr32(uint32_t at, uint32_t v) { *reinterpret_cast<volatile uint32_t *>(gTcm.va + at) = v; __asm__ volatile("dsb sy" ::: "memory"); }
void tcmWr16(uint32_t at, uint16_t v)
{
  *reinterpret_cast<volatile uint16_t *>(gTcm.va + at) = v;
  __asm__ volatile("dsb sy" ::: "memory");
}
void doorbell(uint32_t reg) { bpWr(gPcie2->base + reg, 1); }   // H2D_MAILBOX_0 0x140, _1 0x144

// One message on an H2D ring; false when the ring is full
bool h2dPost(unsigned id, const void *msg, size_t len)
{
  Ring &g = gRing[id];
  g.r = tcm16(g.ridx);
  if ((uint16_t) ((g.w + 1) % g.max) == g.r) return false;
  uint8_t *at = g.dma.va + (size_t) g.w * g.size;
  bzero(at, g.size);
  memcpy(at, msg, len < g.size ? len : g.size);
  __asm__ volatile("dsb sy" ::: "memory");
  g.w = (uint16_t) ((g.w + 1) % g.max);
  tcmWr16(g.widx, g.w);
  doorbell(0x140);
  return true;
}

struct Common { uint8_t type, ifidx, flags, rsvd; uint32_t request; };
struct IoctlReq { Common msg; uint32_t cmd; uint16_t trans, inLen, outLen, rsvd[3]; uint32_t lo, hi, rsvd1[2]; };
struct BufPost { Common msg; uint16_t len, rsvd[3]; uint32_t lo, hi, rsvd1[4]; };
static_assert(sizeof(IoctlReq) == 40 && sizeof(BufPost) == 40, "msgbuf layouts");

constexpr unsigned kCtlBufs = 8, kCtlBufSize = 8192;
Dma gIoctlBuf, gRespBuf[kCtlBufs], gEventBuf[kCtlBufs], gScratch, gRingUpd;
constexpr uint32_t kRespId = 0x100, kEventId = 0x200, kIoctlReqId = 0xfffe;
uint32_t gRxOffset;

// What the firmware says a control buffer holds, cut to what is there after its offset
unsigned inCtlBuf(unsigned len)
{
  const unsigned room = gRxOffset < kCtlBufSize ? kCtlBufSize - gRxOffset : 0;
  return len < room ? len : room;
}

bool postCtl(bool event, unsigned i)
{
  BufPost m = {};
  m.msg.type = event ? 0xd : 0xb;
  m.msg.request = (event ? kEventId : kRespId) + i;
  m.len = kCtlBufSize;
  const uint64_t pa = (event ? gEventBuf[i] : gRespBuf[i]).pa;
  m.lo = (uint32_t) pa;
  m.hi = (uint32_t) (pa >> 32);
  return h2dPost(0, &m, sizeof m);
}

// The scan's counts. BSSIDs are kept only to count distinct ones; nothing about a network is logged.
struct Scan {
  unsigned events, results, entries, hidden, band2, band5, band6, other, done, status;
  uint8_t seen[128][6];
  unsigned distinct;
} gScan;
unsigned gEvents, gUnknown, gGenStatus;
volatile int gFlowStatus = -1;   // the TX flow ring's create status (stage 6)
volatile int gFlowDeleted;       // its delete was answered (stage 7)
// Ioctl completion
volatile bool gIoctlDone;
int16_t gIoctlStatus;
uint16_t gIoctlLen;
uint32_t gIoctlBufId;

void onJoinEvent(uint32_t type, uint32_t status, uint32_t reason, uint16_t flags);
bool gStation;                                  // s9wifi=7
void keepBss(const uint8_t *bss, uint32_t len);   // stage 7: a scan result for iOS's list
void onEvent(const uint8_t *p, unsigned len)
{
  gEvents++;
  if (len < 72) return;
  auto be32 = [&](unsigned o) { return (uint32_t) p[o] << 24 | (uint32_t) p[o + 1] << 16 | (uint32_t) p[o + 2] << 8 | p[o + 3]; };
  if (p[12] != 0x88 || p[13] != 0x6c) return;   // ETHER_TYPE_BRCM
  const uint32_t type = be32(28), status = be32(32), datalen = be32(44);
  if (type != 69) {                              // not BRCMF_E_ESCAN_RESULT: the join's
    onJoinEvent(type, status, be32(36), (uint16_t) (p[26] << 8 | p[27]));
    return;
  }
  gScan.events++;
  if (status != 8) { gScan.done = 1; gScan.status = status; return; }   // anything but PARTIAL ends the scan
  if (datalen < 12 || datalen > len - 72) return;
  const uint8_t *r = p + 72;
  const uint16_t count = (uint16_t) (r[10] | r[11] << 8);
  gScan.results++;
  const uint8_t *bss = r + 12;
  for (unsigned k = 0; k < count; k++) {
    if (bss + 80 > r + datalen) break;
    const uint32_t blen = (uint32_t) (bss[4] | bss[5] << 8 | bss[6] << 16 | (uint32_t) bss[7] << 24);
    gScan.entries++;
    if (gStation && blen >= 128 && blen <= 4096 && bss + blen <= r + datalen) keepBss(bss, blen);
    bool known = false;
    for (unsigned j = 0; j < gScan.distinct && !known; j++) known = !memcmp(gScan.seen[j], bss + 8, 6);
    if (!known) {
      if (gScan.distinct < 128) memcpy(gScan.seen[gScan.distinct], bss + 8, 6);
      gScan.distinct++;
      if (bss[18] == 0) gScan.hidden++;          // SSID_len
      const uint16_t chanspec = (uint16_t) (bss[72] | bss[73] << 8), band = chanspec & 0xc000;
      if (band == 0) gScan.band2++;
      else if (band == 0xc000) gScan.band5++;
      else if (band == 0x8000) gScan.band6++;
      else gScan.other++;
    }
    if (blen < 80 || blen > 4096) break;
    bss += blen;
  }
}

// Drains the D2H control complete ring
void pollCtl()
{
  Ring &g = gRing[2];
  g.w = tcm16(g.widx);
  if (g.w >= g.max) return;
  bool moved = false;
  while (g.r != g.w) {
    const uint8_t *m = g.dma.va + (size_t) g.r * g.size;
    const uint8_t type = m[0];
    uint32_t request;
    memcpy(&request, m + 4, 4);
    if (type == 0xc) {                           // IOCTL_CMPLT
      int16_t st;
      uint16_t rl;
      memcpy(&st, m + 8, 2);
      memcpy(&rl, m + 12, 2);
      gIoctlStatus = st;
      gIoctlLen = rl;
      gIoctlBufId = request;
      gIoctlDone = true;
    } else if (type == 0xe) {                    // WL_EVENT
      uint16_t el;
      memcpy(&el, m + 12, 2);
      const unsigned i = request - kEventId;
      if (i < kCtlBufs) {
        onEvent(gEventBuf[i].va + gRxOffset, inCtlBuf(el));
        postCtl(true, i);
      }
    } else if (type == 0x4) {                    // FLOW_RING_CREATE_CMPLT
      int16_t st;
      memcpy(&st, m + 8, 2);
      gFlowStatus = st;
    } else if (type == 0x6) {                    // FLOW_RING_DELETE_CMPLT
      gFlowDeleted = 1;
    } else if (type == 0xa) {                    // IOCTLPTR_REQ_ACK
    } else if (type == 0x1 || type == 0x2) {
      gGenStatus++;
      int16_t st;
      memcpy(&st, m + 8, 2);
      IOLog("s9wifi: msgbuf: %s status %d\n", type == 1 ? "general" : "ring", st);
    } else {
      gUnknown++;
    }
    g.r = (uint16_t) ((g.r + 1) % g.max);
    moved = true;
  }
  if (moved) tcmWr16(g.ridx, g.r);
}

uint16_t gTrans;
bool gScanV2;   // the escan parameters' version
// An ioctl: in is the request (an iovar's name, NUL, then its data), out gets up to outLen bytes of the answer. Returns the
// firmware's status, or -1000 on a timeout.
int ioctl(uint32_t cmd, const void *in, size_t inLen, void *out, size_t outLen, uint16_t *gotLen = nullptr)
{
  const size_t len = inLen > outLen ? inLen : outLen;
  if (len > kCtlBufSize) return -1001;
  bzero(gIoctlBuf.va, len);
  memcpy(gIoctlBuf.va, in, inLen);
  __asm__ volatile("dsb sy" ::: "memory");
  IoctlReq m = {};
  m.msg.type = 0x9;
  m.msg.request = kIoctlReqId;
  m.cmd = cmd;
  m.trans = ++gTrans;
  m.inLen = (uint16_t) (inLen < 1518 ? inLen : 1518);
  m.outLen = (uint16_t) len;
  m.lo = (uint32_t) gIoctlBuf.pa;
  m.hi = (uint32_t) (gIoctlBuf.pa >> 32);
  gIoctlDone = false;
  if (!h2dPost(0, &m, sizeof m)) return -1002;
  const uint64_t t0 = nowUs();
  while (!gIoctlDone && nowUs() - t0 < 2000000) {
    pollCtl();
    if (!gIoctlDone) IOSleep(1);
  }
  if (!gIoctlDone) return -1000;
  const unsigned i = gIoctlBufId - kRespId;
  if (i < kCtlBufs) {
    if (out) {
      bzero(out, outLen);
      memcpy(out, gRespBuf[i].va + gRxOffset, inCtlBuf(gIoctlLen < outLen ? gIoctlLen : (unsigned) outLen));
    }
    postCtl(false, i);
  }
  if (gotLen) *gotLen = gIoctlLen;
  return gIoctlStatus;
}
int iovarGet(const char *name, void *out, size_t outLen, uint16_t *gotLen = nullptr)
{
  return ioctl(262, name, strlen(name) + 1, out, outLen, gotLen);
}
int iovarSet(const char *name, const void *data, size_t len)
{
  uint8_t buf[1600];
  const size_t n = strlen(name) + 1;
  if (n + len > sizeof buf) return -1003;
  memcpy(buf, name, n);
  memcpy(buf + n, data, len);
  return ioctl(263, buf, n + len, nullptr, 0);
}
// A printable first line of a firmware string, with MAC-like words masked as in the console
void logString(const char *what, const char *text, size_t len)
{
  char line[128];
  size_t n = 0;
  for (size_t i = 0; i < len && n < sizeof line - 1 && text[i] && text[i] != '\n'; i++) line[n++] = (text[i] >= 32 && text[i] < 127) ? text[i] : '.';
  line[n] = 0;
  for (size_t i = 0; i < n;) {
    size_t j = i;
    unsigned colons = 0;
    while (j < n && line[j] != ' ') colons += line[j++] == ':';
    if (colons >= 2) for (size_t k = i; k < j; k++) if (line[k] != ':') line[k] = 'x';
    i = j + 1;
  }
  IOLog("s9wifi: %s: %s\n", what, line);
}

constexpr const char *kClmPath = "/private/var/s9dev/firmware/brcmfmac4361-pcie.clm_blob";
int clmLoad()
{
  uint8_t *blob = nullptr;
  size_t len = 0;
  int error = readFile(kClmPath, &blob, &len);
  if (error) { IOLog("s9wifi: %s: %d\n", kClmPath, error); return error; }
  uint8_t chunk[12 + 1400];
  int st = 0;
  unsigned n = 0;
  for (size_t off = 0; off < len && !st; off += 1400, n++) {
    const uint32_t part = (uint32_t) (len - off < 1400 ? len - off : 1400);
    uint16_t flag = (uint16_t) (1u << 12 | (off == 0 ? 2u : 0u) | (off + part >= len ? 4u : 0u));
    const uint16_t type = 2;   // DL_TYPE_CLM
    const uint32_t crc = 0;
    memcpy(chunk, &flag, 2);
    memcpy(chunk + 2, &type, 2);
    memcpy(chunk + 4, &part, 4);
    memcpy(chunk + 8, &crc, 4);
    memcpy(chunk + 12, blob + off, part);
    st = iovarSet("clmload", chunk, 12 + part);
  }
  uint32_t status = ~0u;
  const int sst = iovarGet("clmload_status", &status, sizeof status);
  IOLog("s9wifi: clm: %lu bytes in %u chunks, last status %d; clmload_status %d (%u)\n", (unsigned long) len, n, st, sst, status);
  IOFreeData(blob, len);
  return st;
}

void msgbuf()
{
  if (!gPcie2) { IOLog("s9wifi: no PCIe2 core\n"); return; }
  if (!smmuSetup()) { IOLog("s9wifi: smmu: setup failed, stopping\n"); return; }
  const uint32_t ringinfo = tcmRd(gShared + 48);
  gRxOffset = tcmRd(gShared + 36) & 0xffff;
  if (ringinfo < kRamBase || ringinfo + 60 > kRamBase + gRamSize) { IOLog("s9wifi: ring info %#x out of RAM\n", ringinfo); return; }
  const uint32_t ringmem = tcmRd(ringinfo), h2dW = tcmRd(ringinfo + 4), h2dR = tcmRd(ringinfo + 8), d2hW = tcmRd(ringinfo + 12),
                 d2hR = tcmRd(ringinfo + 16), counts = tcmRd(ringinfo + 52), completions = tcmRd(ringinfo + 56) & 0xffff;
  IOLog("s9wifi: rings: mem %#x, h2d w/r %#x/%#x, d2h w/r %#x/%#x; max flow %u, submission %u, completion %u; rx offset %u\n", ringmem,
        h2dW, h2dR, d2hW, d2hR, counts & 0xffff, counts >> 16, completions, gRxOffset);
  for (unsigned id = 0; id < 5; id++) {
    Ring &g = gRing[id];
    const bool h2d = id < 2;
    const unsigned j = h2d ? id : id - 2;
    g.mem = ringmem + 16 * id;
    g.widx = (h2d ? h2dW : d2hW) + 4 * j;
    g.ridx = (h2d ? h2dR : d2hR) + 4 * j;
    g.max = kRingMax[id];
    g.size = kRingSize[id];
    g.w = g.r = 0;
    if (!g.dma.alloc((size_t) g.max * g.size)) { IOLog("s9wifi: ring %u: no DMA memory\n", id); return; }
    tcmWr32(g.mem + 8, (uint32_t) g.dma.pa);
    tcmWr32(g.mem + 12, (uint32_t) (g.dma.pa >> 32));
    tcmWr16(g.mem + 4, g.max);
    tcmWr16(g.mem + 6, g.size);
  }
  if (!gIoctlBuf.alloc(kCtlBufSize) || !gScratch.alloc(4096) || !gRingUpd.alloc(4096)) { IOLog("s9wifi: no DMA memory\n"); return; }
  for (unsigned i = 0; i < kCtlBufs; i++)
    if (!gRespBuf[i].alloc(kCtlBufSize) || !gEventBuf[i].alloc(kCtlBufSize)) { IOLog("s9wifi: no DMA memory\n"); return; }
  // brcmf_pcie_init_scratchbuffers: the D2H scratch (8 bytes) and ring-update (1024) buffers
  tcmWr32(gShared + 56, (uint32_t) gScratch.pa); tcmWr32(gShared + 60, (uint32_t) (gScratch.pa >> 32)); tcmWr32(gShared + 52, 8);
  tcmWr32(gShared + 68, (uint32_t) gRingUpd.pa); tcmWr32(gShared + 72, (uint32_t) (gRingUpd.pa >> 32)); tcmWr32(gShared + 64, 1024);
  IOLog("s9wifi: rings at %#llx..%#llx (ctl submit %#llx), ioctl buffer %#llx\n", gRing[0].dma.pa, gRing[4].dma.pa, gRing[0].dma.pa,
        gIoctlBuf.pa);
  // brcmf_pcie_hostready (the firmware asks for it: HOSTRDY_DB1), then the control buffers
  if (tcmRd(gShared) & 0x10000000u) doorbell(0x144);
  unsigned posted = 0;
  for (unsigned i = 0; i < kCtlBufs; i++) posted += postCtl(true, i) + postCtl(false, i);
  IOSleep(100);
  pollCtl();
  smmuLog("after posting");
  IOLog("s9wifi: msgbuf: %u control buffers posted; ring 0 r %u w %u, ring 2 r %u w %u; %u general/ring status, %u unknown\n", posted,
        tcm16(gRing[0].ridx), gRing[0].w, gRing[2].r, tcm16(gRing[2].widx), gGenStatus, gUnknown);
  // The first ioctl: the version string
  char ver[256];
  uint16_t got = 0;
  int st = iovarGet("ver", ver, sizeof ver, &got);
  IOLog("s9wifi: ioctl ver: status %d, %u bytes\n", st, got);
  smmuLog("after ver");
  if (st == -1000) { logConsole(gShared, 30); return; }
  if (!st) logString("ver", ver, got);
  clmLoad();
  char clmver[256];
  if (!iovarGet("clmver", clmver, sizeof clmver, &got)) logString("clmver", clmver, got);
  uint32_t scanVer = 0;
  const int sv = iovarGet("scan_ver", &scanVer, sizeof scanVer);
  uint32_t one = 1;
  gScanV2 = sv == 0 && scanVer >= 2;
  if (gStation) return;                           // stage 7 sets the address first, then turns the radio on and scans when asked
  const int up = ioctl(2, &one, 4, nullptr, 0);   // WLC_UP
  uint8_t mask[64] = {};
  uint16_t maskLen = 0;
  const int mg = iovarGet("event_msgs", mask, sizeof mask, &maskLen);
  if (maskLen > sizeof mask || !maskLen) maskLen = 18;
  mask[69 / 8] |= 1u << (69 % 8);
  const int ms = iovarSet("event_msgs", mask, maskLen);
  IOLog("s9wifi: scan_ver %d (%u), up %d, event_msgs get %d (%u bytes) set %d\n", sv, scanVer, up, mg, maskLen, ms);
  // escan: v2 when the firmware has scan_ver 2, else v1; all channels, broadcast BSSID, any BSS type, active, firmware's times
  uint8_t esc[80] = {};
  size_t escLen;
  const uint16_t action = 1, sync = 0x1234;
  const bool v2 = sv == 0 && scanVer >= 2;
  uint32_t ver32 = v2 ? 2 : 1;
  memcpy(esc, &ver32, 4);
  memcpy(esc + 4, &action, 2);
  memcpy(esc + 6, &sync, 2);
  uint8_t *pr = esc + 8;
  const int32_t dflt = -1;
  if (v2) {
    const uint16_t pv = 2, plen = 72;
    memcpy(pr, &pv, 2);
    memcpy(pr + 2, &plen, 2);
    memset(pr + 40, 0xff, 6);   // after the version, length and SSID: the BSSID
    pr[46] = 2;                 // DOT11_BSSTYPE_ANY
    // scan_type (u32 at 48) 0: active; nprobes, active, passive and home times -1; channel_num 0
    for (unsigned o = 52; o < 68; o += 4) memcpy(pr + o, &dflt, 4);
    escLen = 8 + 72;
  } else {
    memset(pr + 36, 0xff, 6);
    pr[42] = 2;
    pr[43] = 0;
    for (unsigned o = 44; o < 60; o += 4) memcpy(pr + o, &dflt, 4);
    escLen = 8 + 64;
  }
  bzero(&gScan, sizeof gScan);
  const uint64_t t0 = nowUs();
  st = iovarSet("escan", esc, escLen);
  IOLog("s9wifi: escan v%u: status %d\n", v2 ? 2 : 1, st);
  while (!st && !gScan.done && nowUs() - t0 < 20000000) {
    pollCtl();
    IOSleep(5);
  }
  IOLog("s9wifi: scan %s after %llu ms (status %u): %u networks seen (%u on 2.4 GHz, %u on 5 GHz, %u on 6 GHz, %u other; %u hidden), "
        "%u results in %u events, %u escan events, %u events in all\n", gScan.done ? "done" : "NOT done", (nowUs() - t0) / 1000,
        gScan.status, gScan.distinct, gScan.band2, gScan.band5, gScan.band6, gScan.other, gScan.hidden, gScan.entries, gScan.results,
        gScan.events, gEvents);
  smmuLog("after scan");
  logConsole(gShared, 20);
}

// Stage 6: association (milestone 3) and the interface. WPA2-PSK with CCMP, the 4-way handshake on the host (this firmware has no
// sup_wpa), the data path (one TX flow ring, RX buffers), a DHCP client in the driver, then an Ethernet ifnet "s9wl0" carrying the
// lease, for iOS's own IP stack. The network's name and PMK come from /private/var/s9dev/etc/wifi.conf (make-wifi-conf.py, placed by
// the user). The log has states and counts only: never the name, the PMK, a key, a MAC or an IP address.
constexpr const char *kConfPath = "/private/var/s9dev/etc/wifi.conf";
uint8_t gSsid[32], gSsidLen, gPmk[32], gMac[6], gAp[6];
bool gHaveConf;

int hexVal(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
size_t hexField(const char *text, size_t len, const char *key, uint8_t *out, size_t max)
{
  const size_t k = strlen(key);
  for (size_t i = 0; i + k < len; i++) {
    if ((i && text[i - 1] != '\n') || strncmp(text + i, key, k)) continue;
    size_t n = 0;
    for (size_t j = i + k; j + 1 < len && n < max; j += 2) {
      const int hi = hexVal(text[j]), lo = hexVal(text[j + 1]);
      if (hi < 0 || lo < 0) break;
      out[n++] = (uint8_t) (hi << 4 | lo);
    }
    return n;
  }
  return 0;
}
bool readConf()
{
  uint8_t *text = nullptr;
  size_t len = 0;
  const int error = readFile(kConfPath, &text, &len);
  if (error) { IOLog("s9wifi: join: no config (%s: %d)\n", kConfPath, error); return false; }
  gSsidLen = (uint8_t) hexField(reinterpret_cast<char *>(text), len, "ssid=", gSsid, 32);
  const size_t pmk = hexField(reinterpret_cast<char *>(text), len, "pmk=", gPmk, 32);
  bzero(text, len);
  IOFreeData(text, len);
  gHaveConf = gSsidLen > 0 && pmk == 32;
  IOLog("s9wifi: join: config %s\n", gHaveConf ? "read" : "malformed (want ssid=<hex> and pmk=<64 hex>)");
  return gHaveConf;
}

// HMAC-SHA1, the 802.11i PRF, and RFC 3394 AES key unwrap
void hmacSha1(const uint8_t *key, size_t klen, const uint8_t *const *parts, const size_t *lens, unsigned n, uint8_t out[20])
{
  uint8_t k[64] = {}, pad[64];
  if (klen > 64) { SHA1_CTX c; SHA1Init(&c); SHA1Update(&c, key, klen); SHA1Final(k, &c); } else memcpy(k, key, klen);
  SHA1_CTX c;
  for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
  SHA1Init(&c);
  SHA1Update(&c, pad, 64);
  for (unsigned i = 0; i < n; i++) SHA1Update(&c, parts[i], lens[i]);
  uint8_t inner[20];
  SHA1Final(inner, &c);
  for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
  SHA1Init(&c);
  SHA1Update(&c, pad, 64);
  SHA1Update(&c, inner, 20);
  SHA1Final(out, &c);
  bzero(k, sizeof k);
  bzero(pad, sizeof pad);
}
void prf(const uint8_t *key, size_t klen, const char *label, const uint8_t *data, size_t dlen, uint8_t *out, size_t olen)
{
  const uint8_t zero = 0;
  for (uint8_t i = 0; olen; i++) {
    const uint8_t *parts[4] = {reinterpret_cast<const uint8_t *>(label), &zero, data, &i};
    const size_t lens[4] = {strlen(label), 1, dlen, 1};
    uint8_t h[20];
    hmacSha1(key, klen, parts, lens, 4, h);
    const size_t n = olen < 20 ? olen : 20;
    memcpy(out, h, n);
    out += n;
    olen -= n;
  }
}
bool aesUnwrap(const uint8_t kek[16], const uint8_t *in, size_t len, uint8_t *out)
{
  if (len < 24 || len % 8) return false;
  const size_t n = len / 8 - 1;
  aes_decrypt_ctx ctx[1];
  aes_decrypt_key128(kek, ctx);
  uint8_t a[8], b[16];
  const uint8_t zero[16] = {};
  memcpy(a, in, 8);
  memcpy(out, in + 8, n * 8);
  for (int j = 5; j >= 0; j--)
    for (size_t i = n; i >= 1; i--) {
      const uint64_t t = (uint64_t) n * (uint64_t) j + i;
      memcpy(b, a, 8);
      for (int x = 0; x < 8; x++) b[7 - x] ^= (uint8_t) (t >> (8 * x));
      memcpy(b + 8, out + (i - 1) * 8, 8);
      aes_decrypt_cbc(b, zero, 1, b, ctx);
      memcpy(a, b, 8);
      memcpy(out + (i - 1) * 8, b + 8, 8);
    }
  bzero(ctx, sizeof ctx);
  for (int x = 0; x < 8; x++) if (a[x] != 0xa6) return false;
  return true;
}

// The data path. RX: 256 buffers of 2 KiB posted on ring 1, completed on ring 4. TX: flow ring 0 (ring id 2), 256 buffers of 2 KiB (64 until 2026-12-26: a fast download dropped a quarter of its ACKs),
// completed on ring 3. TX can come from the interface's output (another thread), so TX state is under gTxLock.
constexpr unsigned kRxBufs = 256, kTxBufs = 256, kBuf = 2048;
constexpr uint32_t kRxId = 0x10000, kTxId = 0x20000;
Dma gRxPool, gTxPool;
Ring gFlow;
bool gTxBusy[kTxBufs];
IOLock *gTxLock;
volatile uint32_t gTxDonePkt = ~0u;
unsigned gRxFrames, gTxFrames, gTxDrops, gRxDrops;

bool ringPost(Ring &g, const void *msg, size_t len)
{
  g.r = tcm16(g.ridx);
  if ((uint16_t) ((g.w + 1) % g.max) == g.r) return false;
  uint8_t *at = g.dma.va + (size_t) g.w * g.size;
  bzero(at, g.size);
  memcpy(at, msg, len < g.size ? len : g.size);
  __asm__ volatile("dsb sy" ::: "memory");
  g.w = (uint16_t) ((g.w + 1) % g.max);
  tcmWr16(g.widx, g.w);
  doorbell(0x140);
  return true;
}
bool postRx(unsigned i)
{
  uint8_t m[32] = {};
  m[0] = 0x11;   // RXBUF_POST
  const uint32_t id = kRxId + i;
  memcpy(m + 4, &id, 4);
  const uint16_t blen = kBuf;
  memcpy(m + 10, &blen, 2);
  const uint64_t pa = gRxPool.pa + (uint64_t) i * kBuf;
  memcpy(m + 24, &pa, 8);
  return ringPost(gRing[1], m, sizeof m);
}

// The chip's TX completions: their buffers are free again. With gTxLock held (the station's loop and the sender both come here)
void reapTx()
{
  Ring &g = gRing[3];
  g.w = tcm16(g.widx);
  if (g.r == g.w || g.w >= g.max) return;
  while (g.r != g.w) {
    const uint8_t *m = g.dma.va + (size_t) g.r * g.size;
    uint32_t id;
    memcpy(&id, m + 4, 4);
    if (id >= kTxId && id < kTxId + kTxBufs) gTxBusy[id - kTxId] = false;
    gTxDonePkt = id;
    g.r = (uint16_t) ((g.r + 1) % g.max);
  }
  tcmWr16(g.ridx, g.r);
}
void pollTx()
{
  IOLockLock(gTxLock);
  reapTx();
  IOLockUnlock(gTxLock);
}

// One Ethernet frame out through the flow ring: the 14-byte header goes in the message, the rest in a TX buffer
bool txFrame(const uint8_t *frame, size_t len, uint32_t *pkt = nullptr)
{
  if (len < 14 || len > kBuf + 14 || gFlowStatus != 0) return false;
  IOLockLock(gTxLock);
  auto freeBuf = [] { unsigned n = 0; while (n < kTxBufs && gTxBusy[n]) n++; return n; };
  unsigned i = freeBuf();
  if (i == kTxBufs) { reapTx(); i = freeBuf(); }   // don't wait for the station's loop, which sleeps 4 ms or sits in a chip command
  bool ok = false;
  if (i < kTxBufs) {
    uint8_t *buf = gTxPool.va + (size_t) i * kBuf;
    memcpy(buf, frame + 14, len - 14);
    __asm__ volatile("dsb sy" ::: "memory");
    uint8_t m[48] = {};
    m[0] = 0xf;      // TX_POST
    m[2] = 0x01;     // 802.3, priority 0
    const uint32_t id = kTxId + i;
    memcpy(m + 4, &id, 4);
    memcpy(m + 8, frame, 14);
    m[23] = 1;       // seg_cnt
    const uint64_t pa = gTxPool.pa + (uint64_t) i * kBuf;
    memcpy(m + 32, &pa, 8);
    const uint16_t dlen = (uint16_t) (len - 14);
    memcpy(m + 42, &dlen, 2);
    ok = ringPost(gFlow, m, sizeof m);
    if (ok) { gTxBusy[i] = true; gTxFrames++; if (pkt) *pkt = id; }
  }
  if (!ok) gTxDrops++;
  IOLockUnlock(gTxLock);
  return ok;
}
bool createFlow()
{
  gFlow.max = 512;
  gFlow.size = 48;
  gFlow.w = gFlow.r = 0;
  const uint32_t h2dW = tcmRd(tcmRd(gShared + 48) + 4), h2dR = tcmRd(tcmRd(gShared + 48) + 8);
  gFlow.widx = h2dW + 4 * 2;   // flow ring 0 follows the two common H2D rings
  gFlow.ridx = h2dR + 4 * 2;
  if (!gFlow.dma.pa && !gFlow.dma.alloc((size_t) gFlow.max * gFlow.size)) return false;
  tcmWr16(gFlow.widx, 0);        // the ring is made again at every join (stage 7), as brcmf_commonring_config does
  tcmWr16(gFlow.ridx, 0);
  uint8_t m[40] = {};
  m[0] = 0x3;                    // FLOW_RING_CREATE
  memcpy(m + 8, gAp, 6);         // da
  memcpy(m + 14, gMac, 6);       // sa
  const uint16_t ringId = 2, max = gFlow.max, size = gFlow.size;
  memcpy(m + 22, &ringId, 2);
  memcpy(m + 28, &max, 2);
  memcpy(m + 30, &size, 2);
  memcpy(m + 32, &gFlow.dma.pa, 8);
  gFlowStatus = -1;
  if (!h2dPost(0, m, sizeof m)) return false;
  const uint64_t t0 = nowUs();
  while (gFlowStatus < 0 && nowUs() - t0 < 1000000) { pollCtl(); IOSleep(1); }
  return gFlowStatus == 0;
}

// WPA2: the 4-way handshake and group rekeys (EAPOL-Key, descriptor 2: HMAC-SHA1-128 MIC, AES key wrap)
const uint8_t kRsnIe[] = {0x30, 0x14, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x04, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x04,
                          0x01, 0x00, 0x00, 0x0f, 0xac, 0x02, 0x00, 0x00};
uint8_t gSentRsn[64];            // stage 7: the RSN element the firmware put in the association request, if it could be read
unsigned gSentRsnLen;
struct Wpa {
  uint8_t anonce[32], snonce[32], ptk[48];
  bool havePtk, keysIn, haveReplay;
  uint8_t replay[8];             // of the last frame whose MIC was right
  unsigned m1, m3, group, micBad, unwrapBad;
} gWpa;
enum { kJoinIdle, kJoinAssoc, kJoinLink, kJoinKeys, kJoinLease, kJoinUp, kJoinFailed } gJoin;
unsigned gDeauth, gDeauthReason;
void onStationEvent(uint32_t type, uint32_t status, uint32_t reason, uint16_t flags);
void onStationFrame(const uint8_t *frame, size_t len);

int setKey(unsigned index, const uint8_t *key, const uint8_t *ea, uint32_t flags, const uint8_t *rsc)
{
  uint8_t k[164] = {};
  memcpy(k, &index, 4);
  const uint32_t klen = 16, algo = 4;   // CRYPTO_ALGO_AES_CCM
  memcpy(k + 4, &klen, 4);
  memcpy(k + 8, key, 16);
  memcpy(k + 112, &algo, 4);
  memcpy(k + 116, &flags, 4);
  if (rsc) {
    const uint32_t one = 1, hi = (uint32_t) rsc[2] | (uint32_t) rsc[3] << 8 | (uint32_t) rsc[4] << 16 | (uint32_t) rsc[5] << 24;
    const uint16_t lo = (uint16_t) (rsc[0] | rsc[1] << 8);
    memcpy(k + 132, &one, 4);
    memcpy(k + 140, &hi, 4);
    memcpy(k + 144, &lo, 2);
  }
  if (ea) memcpy(k + 156, ea, 6);
  const int st = iovarSet("wsec_key", k, sizeof k);
  bzero(k, sizeof k);
  return st;
}

// Sends an EAPOL-Key frame to the AP with the given key info, replay counter and nonce (zeros if null) and key data, MIC'd with the KCK
bool sendKey(uint8_t version, uint16_t info, const uint8_t replay[8], const uint8_t *nonce, const uint8_t *data, uint16_t dlen,
             uint32_t *pkt = nullptr)
{
  uint8_t f[14 + 99 + 64] = {};
  if (dlen > 64) return false;
  memcpy(f, gAp, 6);
  memcpy(f + 6, gMac, 6);
  f[12] = 0x88; f[13] = 0x8e;
  uint8_t *e = f + 14;
  const uint16_t body = (uint16_t) (95 + dlen);
  e[0] = version; e[1] = 3; e[2] = (uint8_t) (body >> 8); e[3] = (uint8_t) body;
  e[4] = 2;
  e[5] = (uint8_t) (info >> 8); e[6] = (uint8_t) info;
  memcpy(e + 9, replay, 8);
  if (nonce) memcpy(e + 17, nonce, 32);
  e[97] = (uint8_t) (dlen >> 8); e[98] = (uint8_t) dlen;
  if (dlen) memcpy(e + 99, data, dlen);
  const uint8_t *parts[1] = {e};
  const size_t lens[1] = {(size_t) 4 + body};
  uint8_t mic[20];
  hmacSha1(gWpa.ptk, 16, parts, lens, 1, mic);
  memcpy(e + 81, mic, 16);
  return txFrame(f, 14 + 4 + body, pkt);
}

bool micOk(const uint8_t *e, size_t len)
{
  if (len > 1600) return false;
  uint8_t copy[1600];
  memcpy(copy, e, len);
  bzero(copy + 81, 16);
  const uint8_t *parts[1] = {copy};
  const size_t lens[1] = {len};
  uint8_t mic[20];
  hmacSha1(gWpa.ptk, 16, parts, lens, 1, mic);
  return !memcmp(mic, e + 81, 16);
}

// The GTK KDE (dd len 00-0f-ac 01, key id, reserved, key) in unwrapped key data
bool findGtk(const uint8_t *d, size_t len, uint8_t gtk[16], unsigned *keyid)
{
  for (size_t i = 0; i + 2 <= len;) {
    const uint8_t t = d[i], l = d[i + 1];
    if (t == 0xdd && l >= 6 + 16 && i + 2 + l <= len && d[i + 2] == 0 && d[i + 3] == 0x0f && d[i + 4] == 0xac && d[i + 5] == 1) {
      *keyid = d[i + 6] & 3;
      memcpy(gtk, d + i + 8, 16);
      return true;
    }
    if (t == 0xdd && l == 0) break;   // padding
    i += 2 + (size_t) l;
  }
  return false;
}

void onEapol(const uint8_t *e, size_t len, const uint8_t *src)
{
  if (len < 99 || e[1] != 3 || e[4] != 2) return;
  const size_t body = (size_t) (e[2] << 8 | e[3]);
  if (4 + body > len) return;
  len = 4 + body;
  const uint16_t info = (uint16_t) (e[5] << 8 | e[6]), dlen = (uint16_t) (e[97] << 8 | e[98]);
  if (99 + (size_t) dlen > len) return;
  const uint8_t *replay = e + 9, *nonce = e + 17, *rsc = e + 65, *data = e + 99;
  memcpy(gAp, src, 6);
  if ((info & 0x8) && !(info & 0x100)) {
    // Message 1: the PTK from the PMK, both addresses and both nonces
    gWpa.m1++;
    memcpy(gWpa.anonce, nonce, 32);
    read_random(gWpa.snonce, 32);
    uint8_t d[6 + 6 + 32 + 32];
    const bool apFirst = memcmp(gAp, gMac, 6) < 0, anFirst = memcmp(gWpa.anonce, gWpa.snonce, 32) < 0;
    memcpy(d, apFirst ? gAp : gMac, 6);
    memcpy(d + 6, apFirst ? gMac : gAp, 6);
    memcpy(d + 12, anFirst ? gWpa.anonce : gWpa.snonce, 32);
    memcpy(d + 44, anFirst ? gWpa.snonce : gWpa.anonce, 32);
    prf(gPmk, 32, "Pairwise key expansion", d, sizeof d, gWpa.ptk, 48);
    bzero(d, sizeof d);
    gWpa.havePtk = true;
    gWpa.keysIn = false;           // message 3 brings the keys that go with this PTK
    // It has to repeat the association request's RSN element byte for byte
    const bool sent = gSentRsnLen ? sendKey(e[0], 0x010a, replay, gWpa.snonce, gSentRsn, (uint16_t) gSentRsnLen)
                                  : sendKey(e[0], 0x010a, replay, gWpa.snonce, kRsnIe, sizeof kRsnIe);
    IOLog("s9wifi: join: 4-way: message 1, message 2 %s\n", sent ? "sent" : "NOT sent");
    return;
  }
  if (!gWpa.havePtk) return;
  if (!micOk(e, len)) { gWpa.micBad++; IOLog("s9wifi: join: 4-way: MIC check failed (%u), wrong PMK?\n", gWpa.micBad); return; }
  // A frame older than the last good one is a replay; the same counter is a retry of a message whose answer got lost
  if (gWpa.haveReplay && memcmp(replay, gWpa.replay, 8) < 0) return;
  memcpy(gWpa.replay, replay, 8);
  gWpa.haveReplay = true;
  uint8_t plain[256], gtk[16];
  unsigned keyid = 0;
  bool haveGtk = false;
  if ((info & 0x1000) && dlen >= 24 && dlen <= sizeof plain + 8) {
    if (!aesUnwrap(gWpa.ptk + 16, data, dlen, plain)) { gWpa.unwrapBad++; IOLog("s9wifi: join: key data unwrap failed\n"); return; }
    haveGtk = findGtk(plain, dlen - 8u, gtk, &keyid);
  }
  if (info & 0x8) {
    // Message 3: message 4, then (once it has gone out unencrypted) the PTK and the GTK
    gWpa.m3++;
    uint32_t pkt = ~0u;
    gTxDonePkt = ~0u;
    const bool sent = sendKey(e[0], 0x030a, replay, nullptr, nullptr, 0, &pkt);
    const uint64_t t0 = nowUs();
    while (sent && gTxDonePkt != pkt && nowUs() - t0 < 300000) { pollTx(); IOSleep(1); }
    if (gWpa.keysIn) {               // a repeated message 3: answered, but keys in use are never installed again
      bzero(plain, sizeof plain);
      bzero(gtk, sizeof gtk);
      return;
    }
    const int pst = setKey(0, gWpa.ptk + 32, gAp, 2, nullptr);   // BRCMF_PRIMARY_KEY
    const int gst = haveGtk ? setKey(keyid, gtk, nullptr, 0, rsc) : -2000;
    gWpa.keysIn = !pst && !gst;
    IOLog("s9wifi: join: 4-way: message 3 (MIC ok, group key %s), message 4 %s; pairwise key %d, group key %d: %s\n",
          haveGtk ? "found" : "MISSING", sent ? "sent" : "NOT sent", pst, gst, gWpa.keysIn ? "4-way ok" : "4-way FAILED");
    if (gWpa.keysIn && gJoin < kJoinKeys) gJoin = kJoinKeys;
  } else if (haveGtk) {
    // Group rekey: message 2 and the new GTK
    gWpa.group++;
    const bool sent = sendKey(e[0], 0x0302, replay, nullptr, nullptr, 0);
    const int gst = setKey(keyid, gtk, nullptr, 0, rsc);
    IOLog("s9wifi: join: group rekey %u: reply %s, key %d\n", gWpa.group, sent ? "sent" : "NOT sent", gst);
  }
  bzero(plain, sizeof plain);
  bzero(gtk, sizeof gtk);
}

void onJoinEvent(uint32_t type, uint32_t status, uint32_t reason, uint16_t flags)
{
  if (gStation) { onStationEvent(type, status, reason, flags); return; }
  switch (type) {
  case 0:    // SET_SSID
    IOLog("s9wifi: join: set_ssid status %u (%s)\n", status, status ? "failed" : "assoc ok");
    if (status && gJoin < kJoinUp) gJoin = kJoinFailed;
    break;
  case 16:   // LINK
    IOLog("s9wifi: join: link %s (reason %u)\n", (flags & 1) ? "up" : "down", reason);
    if ((flags & 1) && gJoin < kJoinLink) gJoin = kJoinLink;
    break;
  case 5: case 6: case 11: case 12:   // DEAUTH, DEAUTH_IND, DISASSOC, DISASSOC_IND
    gDeauth++;
    gDeauthReason = reason;
    IOLog("s9wifi: join: %s (reason %u)\n", type < 11 ? "deauthenticated" : "disassociated", reason);
    break;
  default:
    break;
  }
}

// DHCP (RFC 2131), broadcast, on the raw path, before there's an interface
uint32_t gXid, gLeaseIp, gLeaseMask, gLeaseServer, gLeaseRouter, gLeaseTime;
uint32_t gLeaseDns[2];   // option 6, up to two servers (for wifi.lease and s9net)
volatile int gDhcpGot;   // 2 offer, 5 ack, 6 nak
uint32_t gOfferIp, gOfferServer;
uint16_t ipSum(const uint8_t *p, size_t n)
{
  uint32_t s = 0;
  for (size_t i = 0; i + 1 < n; i += 2) s += (uint32_t) (p[i] << 8 | p[i + 1]);
  while (s >> 16) s = (s & 0xffff) + (s >> 16);
  return (uint16_t) ~s;
}
bool dhcpSend(uint8_t type)
{
  uint8_t f[14 + 20 + 8 + 300] = {};
  memset(f, 0xff, 6);
  memcpy(f + 6, gMac, 6);
  f[12] = 0x08;
  uint8_t *ip = f + 14, *udp = ip + 20, *b = udp + 8;
  b[0] = 1; b[1] = 1; b[2] = 6;
  memcpy(b + 4, &gXid, 4);
  b[10] = 0x80;   // broadcast replies
  memcpy(b + 28, gMac, 6);
  b[236] = 99; b[237] = 130; b[238] = 83; b[239] = 99;
  uint8_t *o = b + 240;
  *o++ = 53; *o++ = 1; *o++ = type;
  *o++ = 61; *o++ = 7; *o++ = 1; memcpy(o, gMac, 6); o += 6;
  if (type == 3) {
    *o++ = 50; *o++ = 4; memcpy(o, &gOfferIp, 4); o += 4;
    *o++ = 54; *o++ = 4; memcpy(o, &gOfferServer, 4); o += 4;
  }
  *o++ = 55; *o++ = 4; *o++ = 1; *o++ = 3; *o++ = 6; *o++ = 51;   // mask, router, DNS servers, lease time
  *o++ = 255;
  const size_t blen = (size_t) (o - b) < 300 ? 300 : (size_t) (o - b);
  const size_t ulen = 8 + blen, ilen = 20 + ulen;
  ip[0] = 0x45; ip[2] = (uint8_t) (ilen >> 8); ip[3] = (uint8_t) ilen; ip[8] = 64; ip[9] = 17;
  memset(ip + 16, 0xff, 4);
  const uint16_t sum = ipSum(ip, 20);
  ip[10] = (uint8_t) (sum >> 8); ip[11] = (uint8_t) sum;
  udp[1] = 68; udp[3] = 67; udp[4] = (uint8_t) (ulen >> 8); udp[5] = (uint8_t) ulen;
  return txFrame(f, 14 + ilen);
}
void onDhcp(const uint8_t *ip, size_t len)
{
  if (len < 20 + 8 + 240 || (ip[0] >> 4) != 4 || ip[9] != 17) return;
  const size_t ihl = (size_t) (ip[0] & 0xf) * 4;
  const uint8_t *udp = ip + ihl, *b = udp + 8;
  if (ihl + 8 + 240 > len || udp[2] != 0 || udp[3] != 68 || b[0] != 2 || memcmp(b + 4, &gXid, 4)) return;
  uint8_t type = 0;
  uint32_t server = 0, mask = 0, router = 0, lease = 0, dns[2] = {};
  for (const uint8_t *o = b + 240; o + 2 <= ip + len && *o != 255;) {
    if (*o == 0) { o++; continue; }
    const uint8_t c = o[0], l = o[1];
    if (o + 2 + l > ip + len) break;
    if (c == 53 && l >= 1) type = o[2];
    if (c == 54 && l >= 4) memcpy(&server, o + 2, 4);
    if (c == 1 && l >= 4) memcpy(&mask, o + 2, 4);
    if (c == 3 && l >= 4) memcpy(&router, o + 2, 4);
    if (c == 6 && l >= 4) memcpy(dns, o + 2, l >= 8 ? 8 : 4);
    if (c == 51 && l >= 4) lease = (uint32_t) o[2] << 24 | (uint32_t) o[3] << 16 | (uint32_t) o[4] << 8 | o[5];
    o += 2 + l;
  }
  uint32_t yi;
  memcpy(&yi, b + 16, 4);
  if (type == 2 && gDhcpGot < 2) { gOfferIp = yi; gOfferServer = server; gDhcpGot = 2; }
  else if (type == 5) {
    gLeaseIp = yi; gLeaseMask = mask; gLeaseServer = server; gLeaseRouter = router; gLeaseTime = lease;
    memcpy(gLeaseDns, dns, sizeof gLeaseDns);
    gDhcpGot = 5;
  }
  else if (type == 6) gDhcpGot = 6;
}

// The interface: an Ethernet ifnet, legacy output model
ifnet_t gIfp;
errno_t ifOutput(ifnet_t, mbuf_t m)
{
  uint8_t frame[kBuf + 14];
  const size_t len = mbuf_pkthdr_len(m);
  if (len >= 14 && len <= sizeof frame && !mbuf_copydata(m, 0, len, frame)) txFrame(frame, len);
  else gTxDrops++;
  mbuf_freem(m);
  return 0;
}
errno_t ifIoctl(ifnet_t, unsigned long cmd, void *)
{
  return (cmd == SIOCSIFFLAGS || cmd == SIOCADDMULTI || cmd == SIOCDELMULTI) ? 0 : EOPNOTSUPP;
}
void ifInput(const uint8_t *frame, size_t len)
{
  mbuf_t m = nullptr;
  if (len < 14 || mbuf_getpacket(MBUF_DONTWAIT, &m) || !m) { gRxDrops++; return; }
  if (mbuf_copyback(m, 0, len, frame, MBUF_DONTWAIT)) { mbuf_freem(m); gRxDrops++; return; }
  uint8_t *data = static_cast<uint8_t *>(mbuf_data(m));
  mbuf_pkthdr_setrcvif(m, gIfp);
  mbuf_pkthdr_setheader(m, data);
  mbuf_setdata(m, data + 14, mbuf_len(m) - 14);
  mbuf_pkthdr_setlen(m, len - 14);
  ifnet_input(gIfp, m, nullptr);
}
int ifUp()
{
  const uint8_t bcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
  struct ifnet_init_eparams init = {};
  init.ver = IFNET_INIT_CURRENT_VERSION;
  init.len = sizeof init;
  init.flags = IFNET_INIT_LEGACY;
  init.name = "s9wl";
  init.unit = 0;
  init.family = IFNET_FAMILY_ETHERNET;
  init.type = IFT_ETHER;
  init.output = ifOutput;
  init.demux = ether_demux;
  init.add_proto = ether_add_proto;
  init.del_proto = ether_del_proto;
  init.check_multi = ether_check_multi;
  init.framer_extended = ether_frameout_extended;
  init.ioctl = ifIoctl;
  init.broadcast_addr = bcast;
  init.broadcast_len = 6;
  errno_t e = ifnet_allocate_extended(&init, &gIfp);
  if (e) return 100 + e;
  ifnet_set_mtu(gIfp, 1500);
  ifnet_set_addrlen(gIfp, 6);
  ifnet_set_hdrlen(gIfp, 14);
  ifnet_set_flags(gIfp, IFF_BROADCAST | IFF_SIMPLEX | IFF_MULTICAST | IFF_UP | IFF_RUNNING, 0xffff);
  uint8_t sdlBuf[sizeof(struct sockaddr_dl) + 16] = {};
  struct sockaddr_dl *sdl = reinterpret_cast<struct sockaddr_dl *>(sdlBuf);
  sdl->sdl_len = sizeof(struct sockaddr_dl);
  sdl->sdl_family = AF_LINK;
  sdl->sdl_type = IFT_ETHER;
  sdl->sdl_alen = 6;
  memcpy(LLADDR(sdl), gMac, 6);
  if ((e = ifnet_attach(gIfp, sdl))) return 200 + e;
  // The address, as ifconfig sets one: attach IPv4, then the lease's address and mask
  socket_t so = nullptr;
  if ((e = sock_socket(PF_INET, SOCK_DGRAM, IPPROTO_UDP, nullptr, nullptr, &so))) return 300 + e;
  struct ifreq ifr = {};
  strlcpy(ifr.ifr_name, "s9wl0", sizeof ifr.ifr_name);
  e = sock_ioctl(so, SIOCPROTOATTACH, &ifr);
  struct ifaliasreq ifra = {};
  strlcpy(ifra.ifra_name, "s9wl0", sizeof ifra.ifra_name);
  struct sockaddr_in *a = reinterpret_cast<struct sockaddr_in *>(&ifra.ifra_addr), *mk = reinterpret_cast<struct sockaddr_in *>(&ifra.ifra_mask),
                     *bc = reinterpret_cast<struct sockaddr_in *>(&ifra.ifra_broadaddr);
  a->sin_len = mk->sin_len = bc->sin_len = sizeof(struct sockaddr_in);
  a->sin_family = mk->sin_family = bc->sin_family = AF_INET;
  a->sin_addr.s_addr = gLeaseIp;
  mk->sin_addr.s_addr = gLeaseMask ? gLeaseMask : 0x00ffffffu;
  bc->sin_addr.s_addr = gLeaseIp | ~mk->sin_addr.s_addr;
  const errno_t e2 = sock_ioctl(so, SIOCAIFADDR, &ifra);
  sock_close(so);
  return e2 ? 400 + e2 : (e && e != EEXIST ? 500 + e : 0);
}

// The lease's address, for the debug shell only: written to /private/var/s9dev/run/wifi.addr (root, mode 600, on the Data volume), emptied as
// the join starts. iOS has no ifconfig in the shell's PATH, so this is how experiments/wifi-join.sh finds it. Never logged.
constexpr const char *kAddrPath = "/private/var/s9dev/run/wifi.addr";
// The whole lease, for s9net (package/s9tools/s9net.m), which hands it to configd so iOS routes and resolves through s9wl0:
// /private/var/s9dev/run/wifi.lease, root, mode 600, "key=value" lines (if, addr, mask, router, dns), emptied as the join starts.
// Never logged.
constexpr const char *kLeasePath = "/private/var/s9dev/run/wifi.lease";
int writeRunFile(const char *path, const char *text, int n)
{
  vfs_context_t ctx = vfs_context_create(nullptr);
  if (!ctx) return ENOMEM;
  vnode_t vp = nullptr;
  int error = vnode_open(path, O_CREAT | O_TRUNC | FWRITE | O_NOFOLLOW, 0600, 0, &vp, ctx);
  if (!error) {
    if (n > 0) {
      int resid = 0;
      error = vn_rdwr(UIO_WRITE, vp, const_cast<char *>(text), n, 0, UIO_SYSSPACE, IO_NOAUTH, vfs_context_ucred(ctx), &resid,
                      vfs_context_proc(ctx));
      if (!error && resid) error = EIO;
    }
    vnode_close(vp, FWRITE, ctx);
  }
  vfs_context_rele(ctx);
  return error;
}
int dotted(char *out, size_t size, uint32_t ip)
{
  const uint8_t *b = reinterpret_cast<const uint8_t *>(&ip);
  return snprintf(out, size, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
}
int writeAddr(uint32_t ip)
{
  char text[20] = {};
  int n = 0;
  if (ip) { n = dotted(text, sizeof text, ip); text[n++] = '\n'; }
  const int error = writeRunFile(kAddrPath, text, n);
  bzero(text, sizeof text);
  return error;
}
int writeLease(bool have)
{
  char text[160] = {}, a[16], m[16], r[16], d0[16], d1[16];
  int n = 0;
  if (have) {
    dotted(a, sizeof a, gLeaseIp);
    dotted(m, sizeof m, gLeaseMask ? gLeaseMask : 0x00ffffffu);
    dotted(r, sizeof r, gLeaseRouter);
    dotted(d0, sizeof d0, gLeaseDns[0]);
    dotted(d1, sizeof d1, gLeaseDns[1]);
    n = snprintf(text, sizeof text, "if=s9wl0\naddr=%s\nmask=%s\nrouter=%s\ndns=%s%s%s\n", a, m, gLeaseRouter ? r : "",
                 gLeaseDns[0] ? d0 : "", gLeaseDns[1] ? "," : "", gLeaseDns[1] ? d1 : "");
    if (n < 0 || n >= (int) sizeof text) n = 0;
  }
  const int error = writeRunFile(kLeasePath, text, n);
  bzero(text, sizeof text);
  return error;
}

void onFrame(const uint8_t *f, size_t len)
{
  gRxFrames++;
  if (len < 14) return;
  if (gStation) { onStationFrame(f, len); return; }
  if (f[12] == 0x88 && f[13] == 0x8e) { onEapol(f + 14, len - 14, f + 6); return; }
  if (gIfp) { ifInput(f, len); return; }
  if (f[12] == 0x08 && f[13] == 0x00) onDhcp(f + 14, len - 14);
}
void pollRx()
{
  Ring &g = gRing[4];
  g.w = tcm16(g.widx);
  if (g.w >= g.max) return;
  bool moved = false;
  while (g.r != g.w) {
    const uint8_t *m = g.dma.va + (size_t) g.r * g.size;
    uint32_t id;
    uint16_t dlen, doff;
    memcpy(&id, m + 4, 4);
    memcpy(&dlen, m + 14, 2);
    memcpy(&doff, m + 16, 2);
    if (id >= kRxId && id < kRxId + kRxBufs) {
      const unsigned i = id - kRxId;
      const unsigned off = doff ? doff : gRxOffset;
      if (off + dlen <= kBuf) onFrame(gRxPool.va + (size_t) i * kBuf + off, dlen);
      postRx(i);
    }
    g.r = (uint16_t) ((g.r + 1) % g.max);
    moved = true;
  }
  if (moved) tcmWr16(g.ridx, g.r);
}
void serviceFor(uint64_t us)
{
  const uint64_t t0 = nowUs();
  do { pollCtl(); pollRx(); pollTx(); IOSleep(1); } while (nowUs() - t0 < us);
}

void join()
{
  if (!readConf()) return;
  writeAddr(0);
  writeLease(false);
  if (!(gTxLock = IOLockAlloc()) || !gRxPool.alloc((size_t) kRxBufs * kBuf) || !gTxPool.alloc((size_t) kTxBufs * kBuf)) {
    IOLog("s9wifi: join: no DMA memory\n");
    return;
  }
  unsigned posted = 0;
  for (unsigned i = 0; i < kRxBufs; i++) posted += postRx(i);
  uint16_t got = 0;
  const int mst = iovarGet("cur_etheraddr", gMac, 6, &got);
  // Every event on (the join's, and the scan's)
  uint8_t mask[64];
  memset(mask, 0xff, sizeof mask);
  const int evt = iovarSet("event_msgs", mask, 18);
  uint32_t v;
  v = 1; const int infra = ioctl(20, &v, 4, nullptr, 0);          // WLC_SET_INFRA: BSS
  v = 0; const int auth = ioctl(22, &v, 4, nullptr, 0);           // WLC_SET_AUTH: open system
  v = 4; const int wsec = iovarSet("wsec", &v, 4);                // AES
  v = 0x80; const int wpa = iovarSet("wpa_auth", &v, 4);          // WPA2_AUTH_PSK
  v = 0; const int sup = iovarSet("sup_wpa", &v, 4);              // the host does the handshake
  const int ie = iovarSet("wpaie", kRsnIe, sizeof kRsnIe);
  IOLog("s9wifi: join: %u RX buffers, own address %s, events %d, infra %d auth %d wsec %d wpa_auth %d sup_wpa %d wpaie %d\n", posted,
        mst == 0 && got >= 6 ? "read" : "MISSING", evt, infra, auth, wsec, wpa, sup, ie);
  uint8_t ssid[36] = {};
  const uint32_t slen = gSsidLen;
  memcpy(ssid, &slen, 4);
  memcpy(ssid + 4, gSsid, gSsidLen);
  gJoin = kJoinAssoc;
  const uint64_t t0 = nowUs();
  const int st = ioctl(26, ssid, sizeof ssid, nullptr, 0);         // WLC_SET_SSID
  bzero(ssid, sizeof ssid);
  IOLog("s9wifi: join: set_ssid sent (%d)\n", st);
  while (gJoin != kJoinFailed && gJoin < kJoinLink && nowUs() - t0 < 15000000) serviceFor(10000);
  if (gJoin < kJoinLink) { IOLog("s9wifi: join: no link after %llu ms (%u deauth/disassoc, last reason %u)\n", (nowUs() - t0) / 1000, gDeauth, gDeauthReason); return; }
  const bool flow = createFlow();
  IOLog("s9wifi: join: link up after %llu ms; TX flow ring %s (status %d)\n", (nowUs() - t0) / 1000, flow ? "created" : "FAILED", gFlowStatus);
  if (!flow) return;
  const uint64_t t1 = nowUs();
  while (gJoin < kJoinKeys && nowUs() - t1 < 10000000) serviceFor(5000);
  if (gJoin < kJoinKeys) {
    IOLog("s9wifi: join: no 4-way handshake after 10 s (messages 1: %u, 3: %u, bad MICs %u; %u deauth, reason %u; rx %u tx %u)\n",
          gWpa.m1, gWpa.m3, gWpa.micBad, gDeauth, gDeauthReason, gRxFrames, gTxFrames);
    logConsole(gShared, 20);
    return;
  }
  // DHCP: discover, offer, request, ack (each step up to 4 s, three tries)
  read_random(&gXid, 4);
  const uint64_t t2 = nowUs();
  for (int attempt = 0; attempt < 3 && gDhcpGot < 5; attempt++) {
    gDhcpGot = 0;
    dhcpSend(1);
    const uint64_t a0 = nowUs();
    while (gDhcpGot < 2 && nowUs() - a0 < 4000000) serviceFor(5000);
    if (gDhcpGot != 2) continue;
    dhcpSend(3);
    const uint64_t a1 = nowUs();
    while (gDhcpGot == 2 && nowUs() - a1 < 4000000) serviceFor(5000);
  }
  if (gDhcpGot != 5) { IOLog("s9wifi: join: DHCP %s after %llu ms (rx %u tx %u)\n", gDhcpGot == 6 ? "refused (NAK)" : "no lease", (nowUs() - t2) / 1000, gRxFrames, gTxFrames); return; }
  IOLog("s9wifi: join: DHCP lease ok after %llu ms (lease %u s, %s mask, %s router)\n", (nowUs() - t2) / 1000, gLeaseTime,
        gLeaseMask ? "with" : "no", gLeaseRouter ? "with" : "no");
  gJoin = kJoinLease;
  const int up = ifUp();
  IOLog("s9wifi: join: interface s9wl0 %s (%d)\n", up ? "FAILED" : "up with the lease", up);
  if (up) return;
  const int wa = writeAddr(gLeaseIp), wl = writeLease(true);
  IOLog("s9wifi: join: address file %s (%d), lease file %s (%d; %s DNS)\n", wa ? "NOT written" : "written", wa,
        wl ? "NOT written" : "written", wl, gLeaseDns[0] ? "with" : "no");
  gJoin = kJoinUp;
  // From here the thread is the driver: events, RX into the interface, TX completions. Polled, every 1 ms; a line a minute.
  for (unsigned minute = 1;; minute++) {
    serviceFor(60000000);
    IOLog("s9wifi: %u min: rx %u tx %u frames, %u/%u dropped, %u deauth (last reason %u), %u group rekeys\n", minute, gRxFrames, gTxFrames,
          gRxDrops, gTxDrops, gDeauth, gDeauthReason, gWpa.group);
  }
}

// ---- Stage 7: the station iOS drives ----
// One thread owns the chip: it takes the queued requests (gCmd), runs the join's steps, hands frames to en0 and reports what happened
// (S9Wifi.h's callbacks). Only the transmit path runs on other threads, under gTxLock. gStaLock guards gCmd, gSta and gBss.
// The log has states, counts and result codes only: never a network's name, a key, a MAC or an IP address. The firmware's console is
// not read here either, since it can name networks.
const s9wl_events *gEv;
IOLock *gStaLock;
s9wl_status gSta;
s9wl_bss *gBss;
unsigned gBssCount;
bool gRadioReady;                // the chip is set up; its power is iOS's to switch
volatile uint64_t gBusyUntil;    // poll every millisecond until then
struct {
  bool scan, connect, disconnect, power, powerOn, hasBssid, keyed;
  uint8_t scanSsid[32], scanLen, ssid[32], ssidLen, bssid[6], pmk[32];
  bool held;             // the list as it is was asked for: only a scan-done event is owed
} gCmd;
struct {
  bool lost, open, apKnown;      // the link went away; the network has no key; gAp is the access point the firmware joined
  unsigned lostReason, failStatus;
  uint64_t began, linked;        // the join's start, and the link's
  uint8_t eapol[512];            // a frame that came before the flow ring was made
  size_t eapolLen;
  unsigned joins, ok, losses, scans, badKeys;
} gRun;

bool stationInit()
{
  gStaLock = IOLockAlloc();
  gTxLock = IOLockAlloc();
  gBss = static_cast<s9wl_bss *>(IOMallocData(sizeof(s9wl_bss) * S9WL_MAX_BSS));
  if (gBss) bzero(gBss, sizeof(s9wl_bss) * S9WL_MAX_BSS);
  return gStaLock && gTxLock && gBss;
}

// en0's address: a stable, locally administered one made from the phone's chip ID through SHA-1, so it's known before the firmware
// runs (MobileGestalt looks for it at boot), differs between phones and doesn't give the ID or the module's own address away.
void stationMac()
{
  uint8_t digest[20] = {};
  const char *salt = "s9wl-en0";
  SHA1_CTX c;
  SHA1Init(&c);
  SHA1Update(&c, reinterpret_cast<const uint8_t *>(salt), strlen(salt));
  bool have = false;
  if (IORegistryEntry *chosen = IORegistryEntry::fromPath("/chosen", gIODTPlane)) {
    OSData *id = OSDynamicCast(OSData, chosen->getProperty("unique-chip-id"));
    if (id && id->getLength()) { SHA1Update(&c, static_cast<const uint8_t *>(id->getBytesNoCopy()), id->getLength()); have = true; }
    chosen->release();
  }
  SHA1Final(digest, &c);
  memcpy(gMac, digest, 6);
  gMac[0] = (uint8_t) ((gMac[0] & 0xfe) | 0x02);
  IOLog("s9wifi: station: address made from %s\n", have ? "the chip ID" : "a constant (no chip ID)");
}

// The control channel of a D11AC chanspec
uint8_t controlChannel(uint16_t spec)
{
  const int centre = spec & 0xff, sb = (spec >> 8) & 7, bw = (spec >> 11) & 7;
  const int channel = bw == 3 ? centre - 2 + 4 * (sb & 1) : bw == 4 ? centre - 6 + 4 * (sb & 3) : bw == 5 ? centre - 14 + 4 * sb : centre;
  return (uint8_t) (channel > 0 ? channel : 0);
}

// A scan result (brcmf_bss_info_le) into the list iOS reads: by BSSID, the weakest entry making room when it's full
void keepBss(const uint8_t *b, uint32_t len)
{
  auto le16 = [&](unsigned o) { return (uint16_t) (b[o] | b[o + 1] << 8); };
  const uint16_t spec = le16(72), ieOff = le16(116);
  const uint32_t ieLen = (uint32_t) le16(120) | (uint32_t) le16(122) << 16;
  if ((spec & 0xc000) != 0 && (spec & 0xc000) != 0xc000) return;   // 2.4 and 5 GHz
  if (b[18] > 32 || ieOff > len || ieLen > len - ieOff) return;
  IOLockLock(gStaLock);
  unsigned i = 0, weakest = 0;
  for (; i < gBssCount && memcmp(gBss[i].bssid, b + 8, 6); i++)
    if (gBss[i].rssi < gBss[weakest].rssi) weakest = i;
  const int16_t rssi = (int16_t) le16(78);
  if (i == gBssCount) {
    if (gBssCount < S9WL_MAX_BSS) gBssCount++;
    else if (rssi > gBss[weakest].rssi) i = weakest;
    else { IOLockUnlock(gStaLock); return; }
    bzero(&gBss[i], sizeof gBss[i]);
  }
  s9wl_bss &e = gBss[i];
  memcpy(e.bssid, b + 8, 6);
  // A hidden network's name, learnt from a scan for it, stays when a later beacon leaves it out
  if (b[18] && b[19]) { e.ssid_len = b[18]; bzero(e.ssid, 32); memcpy(e.ssid, b + 19, b[18]); }
  e.channel = controlChannel(spec);
  e.band5 = (spec & 0xc000) == 0xc000;
  e.rssi = rssi;
  e.noise = static_cast<int8_t>(b[80]);
  if (e.noise >= 0) e.noise = -95;
  e.beacon = le16(14);
  e.caps = le16(16);
  e.ie_len = (uint16_t) (ieLen < S9WL_MAX_IE ? ieLen : S9WL_MAX_IE);
  memcpy(e.ie, b + ieOff, e.ie_len);
  e.seen = nowUs();
  IOLockUnlock(gStaLock);
}

// s9wlfake= (tests): made-up networks in the list, so the way from Settings' password sheet to this driver and back can be checked with a
// made-up password and nobody's network. 1: "S9 test", WPA2. 2: "S9 mixed", WPA2 and WPA3 (iOS asks for WPA2 there).
// No access point answers, so joining them fails; with 4, joining "S9 test" is taken for done, without the chip.
int fakeBits() { int v = 0; PE_parse_boot_argn("s9wlfake", &v, sizeof v); return v; }
void keepFake(const char *name, uint8_t last, bool mixed)
{
  static const uint8_t kMixedRsn[] = {0x30, 0x18, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 4, 2, 0, 0, 0x0f, 0xac, 2, 0, 0x0f, 0xac, 8, 0x80, 0};
  const uint8_t bssid[6] = {0x02, 0x53, 0x39, 0x54, 0x53, last}, n = (uint8_t) strlen(name);
  uint8_t b[128 + 64] = {};
  uint8_t *ie = b + 128;
  *ie++ = 0; *ie++ = n; memcpy(ie, name, n); ie += n;
  static const uint8_t rates[] = {1, 8, 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24, 3, 1, 6};
  memcpy(ie, rates, sizeof rates); ie += sizeof rates;
  const size_t rsn = mixed ? sizeof kMixedRsn : sizeof kRsnIe;
  memcpy(ie, mixed ? kMixedRsn : kRsnIe, rsn); ie += rsn;
  const uint16_t spec = 0x1006, rssi = (uint16_t) -40, length = (uint16_t) (ie - b - 128);   // channel 6, 20 MHz
  memcpy(b + 8, bssid, 6);
  b[14] = 100; b[16] = 0x11; b[17] = 0x04;
  b[18] = n; memcpy(b + 19, name, n);
  memcpy(b + 72, &spec, 2); memcpy(b + 78, &rssi, 2);
  b[80] = (uint8_t) -95;
  b[116] = 128; memcpy(b + 120, &length, 2);
  keepBss(b, sizeof b);
}

// What a network asks of a station. RSN element: version, group cipher, pairwise list, AKM list, capabilities.
enum { kNetOpen, kNetPsk, kNetOther };
int networkKind(const s9wl_bss &e, unsigned *group, bool *mixed = nullptr)   // mixed: other ways in too (WPA3, fast roaming)
{
  *group = 4;
  if (mixed) *mixed = false;
  for (unsigned o = 0; o + 2 <= e.ie_len && o + 2 + e.ie[o + 1] <= e.ie_len; o += 2u + e.ie[o + 1]) {
    if (e.ie[o] != 0x30) continue;
    const uint8_t *r = e.ie + o + 2, *end = r + e.ie[o + 1];
    if (end - r < 8) return kNetOther;
    *group = r[5];
    r += 6;
    bool ccmp = false, psk = false;
    unsigned n = (unsigned) (r[0] | r[1] << 8);
    for (r += 2; n && end - r >= 4; n--, r += 4) ccmp |= !r[0] && r[1] == 0x0f && r[2] == 0xac && r[3] == 4;
    if (n || end - r < 2) return kNetOther;
    n = (unsigned) (r[0] | r[1] << 8);
    if (mixed) *mixed = n > 1;
    for (r += 2; n && end - r >= 4; n--, r += 4) psk |= !r[0] && r[1] == 0x0f && r[2] == 0xac && r[3] == 2;
    const bool pmfRequired = end - r >= 2 && (r[0] & 0x40);
    return ccmp && psk && !pmfRequired && *group == 4 ? kNetPsk : kNetOther;
  }
  return (e.caps & 0x10) ? kNetOther : kNetOpen;   // privacy without an RSN element: WEP or WPA1
}

void deleteFlow()
{
  if (gFlowStatus != 0) return;
  IOLockLock(gTxLock);
  gFlowStatus = -1;              // no frame goes in from here on
  IOLockUnlock(gTxLock);
  const uint64_t t0 = nowUs();
  bool busy = true;
  while (busy && nowUs() - t0 < 100000) {
    pollTx();
    busy = false;
    for (unsigned i = 0; i < kTxBufs; i++) busy |= gTxBusy[i];
    if (busy) IOSleep(1);
  }
  uint8_t m[40] = {};
  m[0] = 0x5;                    // FLOW_RING_DELETE
  m[8] = 2;                      // the ring's id
  gFlowDeleted = 0;
  const bool sent = h2dPost(0, m, sizeof m);
  const uint64_t t1 = nowUs();
  while (sent && !gFlowDeleted && nowUs() - t1 < 500000) { pollCtl(); pollTx(); IOSleep(1); }
  if (!gFlowDeleted) IOLog("s9wifi: station: the TX ring's delete was not answered\n");
  IOLockLock(gTxLock);
  for (unsigned i = 0; i < kTxBufs; i++) gTxBusy[i] = false;
  IOLockUnlock(gTxLock);
}

// Leaves the network, if any, and forgets its keys
void stationLeave()
{
  const bool had = gJoin != kJoinIdle;
  gJoin = kJoinIdle;
  gRun.lost = gRun.apKnown = false;
  gRun.eapolLen = 0;
  if (had) {
    uint8_t scb[12] = {};
    scb[0] = 3;                  // reason: the station is leaving
    memcpy(scb + 4, gAp, 6);
    ioctl(52, scb, sizeof scb, nullptr, 0);   // WLC_DISASSOC
    deleteFlow();
    const uint64_t t0 = nowUs();
    while (nowUs() - t0 < 30000) { pollCtl(); IOSleep(1); }   // its events, before another join can take them for its own
  }
  bzero(&gWpa, sizeof gWpa);
  bzero(gPmk, sizeof gPmk);
  gRun.lost = false;
}

bool commandWaiting()
{
  IOLockLock(gStaLock);
  const bool waiting = gCmd.connect || gCmd.disconnect || (gCmd.power && !gCmd.powerOn);
  IOLockUnlock(gStaLock);
  return waiting;
}

// The join ended. A result iOS no longer waits for (it left, or asked for another network meanwhile) isn't reported.
void joinEnded(int result)
{
  const unsigned ms = (unsigned) ((nowUs() - gRun.began) / 1000);
  static const char *const name[] = {"joined", "failed", "timed out", "wrong key"};
  IOLog("s9wifi: station: join %u: %s after %u ms (messages 1: %u, 3: %u, bad MICs %u; status %u, reason %u)\n", gRun.joins, name[result], ms,
        gWpa.m1, gWpa.m3, gWpa.micBad, gRun.failStatus, gRun.lostReason);
  if (result == S9WL_OK) { gJoin = kJoinUp; gRun.ok++; } else { gRun.badKeys += result == S9WL_BADKEY; stationLeave(); }
  if (commandWaiting()) return;
  IOLockLock(gStaLock);
  if (gSta.state != S9WL_OFF) {
    if (result == S9WL_OK) { gSta.state = S9WL_UP; memcpy(gSta.bssid, gAp, 6); }
    else { bzero(&gSta, sizeof gSta); gSta.state = S9WL_IDLE; }
  }
  IOLockUnlock(gStaLock);
  if (gEv) gEv->connect_done(result);
}

void onStationEvent(uint32_t type, uint32_t status, uint32_t reason, uint16_t flags)
{
  if (gJoin == kJoinIdle) return;
  switch (type) {
  case 0:                        // SET_SSID: the firmware's own end of the association
    if (status && gJoin == kJoinAssoc) { gRun.failStatus = status; gJoin = kJoinFailed; }
    break;
  case 16:                       // LINK
    if (flags & 1) { if (gJoin == kJoinAssoc) gJoin = kJoinLink; }
    else if (gJoin > kJoinAssoc && gJoin != kJoinFailed) { gRun.lost = true; gRun.lostReason = reason; }
    break;
  case 5: case 6: case 11: case 12:   // DEAUTH, DEAUTH_IND, DISASSOC, DISASSOC_IND
    gDeauth++;
    gDeauthReason = reason;
    if (gJoin > kJoinAssoc && gJoin != kJoinFailed) { gRun.lost = true; gRun.lostReason = reason; }
    break;
  default:
    break;
  }
}
void onStationFrame(const uint8_t *f, size_t len)
{
  gBusyUntil = nowUs() + 200000;
  if (f[12] == 0x88 && f[13] == 0x8e) {
    if (gRun.open || gJoin == kJoinIdle || gJoin == kJoinFailed) return;
    if (gRun.apKnown && memcmp(f + 6, gAp, 6)) return;              // the handshake is with that access point only
    if (gFlowStatus == 0) onEapol(f + 14, len - 14, f + 6);
    else if (len <= sizeof gRun.eapol) { memcpy(gRun.eapol, f, len); gRun.eapolLen = len; }
    return;
  }
  if (gJoin == kJoinUp && gEv) gEv->rx(f, len);
}

// Starts a join. The result comes from stationStep.
void stationConnect()
{
  uint8_t bssid[6], ssid[48] = {};
  IOLockLock(gStaLock);
  gCmd.connect = false;
  const bool keyed = gCmd.keyed, hasBssid = gCmd.hasBssid;
  gSsidLen = gCmd.ssidLen;
  bzero(gSsid, sizeof gSsid);
  memcpy(gSsid, gCmd.ssid, gSsidLen);
  memcpy(bssid, gCmd.bssid, 6);
  uint8_t pmk[32];
  memcpy(pmk, gCmd.pmk, 32);
  bzero(gCmd.pmk, sizeof gCmd.pmk);
  IOLockUnlock(gStaLock);
  stationLeave();
  memcpy(gPmk, pmk, 32);
  bzero(pmk, sizeof pmk);
  gRun.joins++;
  gRun.began = nowUs();
  gRun.open = !keyed;
  gRun.failStatus = gRun.lostReason = 0;
  // What the scan says the network wants. One it didn't list (hidden) is tried as asked.
  int kind = -1;
  unsigned group = 4;
  IOLockLock(gStaLock);
  for (unsigned i = 0; i < gBssCount; i++) {
    const s9wl_bss &e = gBss[i];
    if (e.ssid_len != gSsidLen || memcmp(e.ssid, gSsid, gSsidLen) || (hasBssid && memcmp(e.bssid, bssid, 6))) continue;
    const int k = networkKind(e, &group);
    if (kind < 0 || k == (keyed ? kNetPsk : kNetOpen)) kind = k;
  }
  IOLockUnlock(gStaLock);
  uint32_t v;
  v = 0; const int auth = ioctl(22, &v, 4, nullptr, 0);             // WLC_SET_AUTH: open system
  v = keyed ? 4 : 0; const int wsec = iovarSet("wsec", &v, 4);      // AES
  v = keyed ? 0x80 : 0; const int wpa = iovarSet("wpa_auth", &v, 4);   // WPA2_AUTH_PSK
  v = 0; iovarSet("sup_wpa", &v, 4);                                 // the host does the handshake (this firmware can't)
  const int ie = iovarSet("wpaie", kRsnIe, keyed ? sizeof kRsnIe : 0);
  IOLog("s9wifi: station: join %u: %s, %s, access point %s; auth %d wsec %d wpa_auth %d wpaie %d\n", gRun.joins, keyed ? "WPA2" : "open",
        kind < 0 ? "not in the scan" : kind == kNetPsk ? "listed as WPA2-PSK" : kind == kNetOpen ? "listed as open" : "listed as another security",
        hasBssid ? "chosen" : "any", auth, wsec, wpa, ie);
  gJoin = kJoinAssoc;
  if (kind == kNetOther || (kind == kNetOpen && keyed) || (kind == kNetPsk && !keyed)) {
    // WPA3 only, WPA1, WEP or a TKIP group key: this firmware or this driver can't
    gRun.failStatus = 1000;
    gJoin = kJoinFailed;
    return;
  }
  if ((fakeBits() & 4) && gSsidLen == 7 && !memcmp(gSsid, "S9 test", 7)) {   // a test's join that works, without the chip
    static const uint8_t ap[6] = {0x02, 0x53, 0x39, 0x54, 0x53, 0x54};
    memcpy(gAp, ap, 6);
    IOLockLock(gStaLock);
    gSta.rssi = -40; gSta.channel = 6; gSta.rate = 72;
    IOLockUnlock(gStaLock);
    gJoin = kJoinKeys;
    return;
  }
  const uint32_t slen = gSsidLen;
  memcpy(ssid, &slen, 4);
  memcpy(ssid + 4, gSsid, gSsidLen);
  if (hasBssid) memcpy(ssid + 36, bssid, 6);                         // brcmf_assoc_params_le: the BSSID, no channel list
  const int st = ioctl(26, ssid, hasBssid ? 48 : 36, nullptr, 0);    // WLC_SET_SSID
  bzero(ssid, sizeof ssid);
  if (st) { gRun.failStatus = (unsigned) -st; gJoin = kJoinFailed; }
}

// The RSN element as it went out (brcmf_get_assoc_ies)
void readSentRsn()
{
  gSentRsnLen = 0;
  uint32_t info[3] = {};
  uint8_t ies[512];
  const int a = iovarGet("assoc_info", info, sizeof info);
  uint32_t n = info[0] < sizeof ies ? info[0] : (uint32_t) sizeof ies;
  const int b = a || !n ? -1 : iovarGet("assoc_req_ies", ies, sizeof ies);
  for (uint32_t o = 0; !b && o + 2 <= n && o + 2 + ies[o + 1] <= n; o += 2u + ies[o + 1])
    if (ies[o] == 0x30 && ies[o + 1] + 2u <= sizeof gSentRsn) {
      gSentRsnLen = ies[o + 1] + 2u;
      memcpy(gSentRsn, ies + o, gSentRsnLen);
      break;
    }
  IOLog("s9wifi: station: RSN element in the association request: %s (%d/%d)\n", !gSentRsnLen ? "not read, using ours" :
        gSentRsnLen == sizeof kRsnIe && !memcmp(gSentRsn, kRsnIe, sizeof kRsnIe) ? "ours" : "changed by the firmware, using that", a, b);
}

// The running join's next step, and a lost link
void stationStep()
{
  if (gJoin == kJoinIdle) return;
  if (gJoin == kJoinFailed) { joinEnded(S9WL_FAILED); return; }
  if (gJoin == kJoinUp) {
    if (!gRun.lost) return;
    const unsigned reason = gRun.lostReason;
    gRun.losses++;
    IOLog("s9wifi: station: link lost (reason %u)\n", reason);
    stationLeave();
    if (commandWaiting()) return;
    IOLockLock(gStaLock);
    if (gSta.state != S9WL_OFF) { bzero(&gSta, sizeof gSta); gSta.state = S9WL_IDLE; }
    IOLockUnlock(gStaLock);
    if (gEv) gEv->link_lost((int) reason);
    return;
  }
  const uint64_t now = nowUs();
  if (gJoin == kJoinAssoc) {
    if (now - gRun.began > 15000000) joinEnded(S9WL_TIMEOUT);
    return;
  }
  if (gJoin == kJoinLink && gFlowStatus != 0) {
    uint8_t ap[8] = {};
    if (!ioctl(23, ap, 6, ap, 6)) { memcpy(gAp, ap, 6); gRun.apKnown = true; }   // WLC_GET_BSSID
    if (!createFlow()) { IOLog("s9wifi: station: no TX ring (status %d)\n", gFlowStatus); joinEnded(S9WL_FAILED); return; }
    gRun.linked = nowUs();
    IOLog("s9wifi: station: associated after %u ms\n", (unsigned) ((gRun.linked - gRun.began) / 1000));
    IOLockLock(gStaLock);
    if (gSta.state == S9WL_ASSOC && !gCmd.connect) gSta.state = S9WL_KEYS;
    IOLockUnlock(gStaLock);
    if (gRun.open) { joinEnded(S9WL_OK); return; }
    readSentRsn();
    if (gRun.eapolLen) {
      const size_t len = gRun.eapolLen;
      gRun.eapolLen = 0;
      if (!gRun.apKnown || !memcmp(gRun.eapol + 6, gAp, 6)) onEapol(gRun.eapol + 14, len - 14, gRun.eapol + 6);
    }
    return;
  }
  if (gJoin == kJoinKeys) { joinEnded(S9WL_OK); return; }
  // Waiting for the handshake. An access point that got message 2 and never sends message 3 didn't like the key.
  if (gRun.lost || now - gRun.linked > 10000000) joinEnded(gWpa.m1 && !gWpa.m3 ? S9WL_BADKEY : gRun.lost ? S9WL_FAILED : S9WL_TIMEOUT);
}

bool startScan(const uint8_t *name, uint8_t len, uint16_t action)
{
  uint8_t esc[80] = {};
  const uint16_t sync = 0x1234;
  const uint32_t version = gScanV2 ? 2 : 1, slen = len;
  memcpy(esc, &version, 4);
  memcpy(esc + 4, &action, 2);
  memcpy(esc + 6, &sync, 2);
  uint8_t *p = esc + 8;
  if (gScanV2) { p[0] = 2; p[2] = 72; p += 4; }
  memcpy(p, &slen, 4);
  if (len) memcpy(p + 4, name, len);
  memset(p + 36, 0xff, 6);
  p[42] = 2;                      // any BSS type
  memset(gScanV2 ? p + 48 : p + 44, 0xff, 16);   // the firmware's own probes and times
  return !iovarSet("escan", esc, gScanV2 ? 80 : 72);
}
void sweepBss()
{
  const uint64_t now = nowUs();
  IOLockLock(gStaLock);
  for (unsigned i = 0; i < gBssCount;)
    if (now - gBss[i].seen > 90000000) { gBssCount--; if (i != gBssCount) gBss[i] = gBss[gBssCount]; } else i++;
  IOLockUnlock(gStaLock);
}

// The radio on, as brcmf_c_preinit_dcmds and brcmf_config_dongle leave a station
int radioUp()
{
  uint32_t v;
  v = 1; ioctl(3, &v, 4, nullptr, 0);                                // WLC_DOWN
  const int mac = iovarSet("cur_etheraddr", gMac, 6);
  // Only what onStationEvent and onEvent use: SET_SSID, DEAUTH(_IND), DISASSOC(_IND), LINK, ESCAN_RESULT. There are eight event buffers.
  uint8_t mask[18] = {};
  const unsigned used[] = {0, 5, 6, 11, 12, 16, 69};
  for (unsigned e : used) mask[e / 8] |= (uint8_t) (1u << (e % 8));
  const int events = iovarSet("event_msgs", mask, sizeof mask);
  v = 1; const int infra = ioctl(20, &v, 4, nullptr, 0);             // WLC_SET_INFRA
  v = 0; ioctl(118, &v, 4, nullptr, 0);                              // WLC_SET_AP
  v = 1; const int roam = iovarSet("roam_off", &v, 4);               // iOS picks the network again when the link goes
  v = 1; const int up = ioctl(2, &v, 4, nullptr, 0);                 // WLC_UP
  v = 1; const int multi = iovarSet("allmulti", &v, 4);              // IPv6 neighbour discovery, Bonjour
  v = 0; ioctl(86, &v, 4, nullptr, 0);                               // WLC_SET_PM: awake while associated
  IOLog("s9wifi: station: radio on: address %d, events %d, infra %d, roam_off %d, up %d, allmulti %d\n", mac, events, infra, roam, up, multi);
  return up;
}

[[noreturn]] void station()
{
  bool on = false, scanning = false;
  const int fake = fakeBits();
  uint64_t scanBegan = 0, nextLook = 0, nextLine = nowUs() + 60000000;
  int16_t told = 0;
  uint32_t powerSave = 0;
  if (!gRxPool.alloc((size_t) kRxBufs * kBuf) || !gTxPool.alloc((size_t) kTxBufs * kBuf)) {
    IOLog("s9wifi: station: no DMA memory\n");
    for (;;) IOSleep(3600000);
  }
  unsigned posted = 0;
  for (unsigned i = 0; i < kRxBufs; i++) posted += postRx(i);
  on = radioUp() == 0;
  IOLog("s9wifi: station: %s, %u RX buffers\n", on ? "ready" : "the radio did NOT come up", posted);
  IOLockLock(gStaLock);
  gRadioReady = true;
  gSta.state = on ? S9WL_IDLE : S9WL_OFF;
  IOLockUnlock(gStaLock);
  native_s9_ufs_log_flush();
  s9_wifi_net_start(gMac);
  for (;;) {
    pollCtl();
    stationStep();               // before the frames: message 1 can follow the link event at once
    pollRx();
    pollTx();
    // iOS's requests, the power first
    IOLockLock(gStaLock);
    const bool power = gCmd.power, wantOn = gCmd.powerOn, leave = gCmd.disconnect, connect = gCmd.connect;
    const bool held = gCmd.held;
    gCmd.power = gCmd.disconnect = gCmd.held = false;
    IOLockUnlock(gStaLock);
    if (power && wantOn != on) {
      if (!wantOn) {
        stationLeave();
        uint32_t v = 1;
        IOLog("s9wifi: station: radio off (%d)\n", ioctl(3, &v, 4, nullptr, 0));
        on = false;
        if (scanning) { scanning = false; if (gEv) gEv->scan_done(); }
        IOLockLock(gStaLock);
        gBssCount = 0;
        if (!gCmd.power) { bzero(&gSta, sizeof gSta); }   // off, unless it was switched on again meanwhile
        IOLockUnlock(gStaLock);
      } else {
        on = radioUp() == 0;
        powerSave = 0;
      }
    }
    if (held && !scanning && gEv) gEv->scan_done();   // a running scan's end answers it otherwise
    if (leave && gJoin != kJoinIdle) { IOLog("s9wifi: station: leaving\n"); stationLeave(); }
    if (connect && on) {
      if (scanning) {            // the join needs the radio on one channel
        startScan(nullptr, 0, 3);
        const uint64_t t0 = nowUs();
        while (!gScan.done && nowUs() - t0 < 300000) { pollCtl(); IOSleep(1); }
        scanning = false;
        if (gEv) gEv->scan_done();
      }
      stationConnect();
      nextLook = 0;
      told = 0;
    }
    const bool joining = gJoin != kJoinIdle && gJoin != kJoinUp;
    if (on && !scanning && !joining) {
      uint8_t name[32], len = 0;
      IOLockLock(gStaLock);
      const bool scan = gCmd.scan;
      if (scan) { len = gCmd.scanLen; memcpy(name, gCmd.scanSsid, 32); gCmd.scan = false; }
      IOLockUnlock(gStaLock);
      if (scan) {
        bzero(&gScan, sizeof gScan);
        scanBegan = nowUs();
        scanning = startScan(name, len, 1);
        gRun.scans++;
        if (!scanning) { IOLog("s9wifi: station: the scan was refused\n"); if (gEv) gEv->scan_done(); }
      }
    }
    const uint64_t now = nowUs();
    if (scanning && (gScan.done || now - scanBegan > 12000000)) {
      scanning = false;
      sweepBss();
      if (fake & 1) keepFake("S9 test", 0x54, false);
      if (fake & 2) keepFake("S9 mixed", 0x55, true);
      if (gRun.scans <= 12 || gRun.scans % 32 == 0) {
        unsigned open = 0, wpa2 = 0, both = 0, other = 0, group;
        IOLockLock(gStaLock);
        for (unsigned i = 0; i < gBssCount; i++) {
          bool mixed;
          const int k = networkKind(gBss[i], &group, &mixed);
          open += k == kNetOpen; wpa2 += k == kNetPsk && !mixed; both += k == kNetPsk && mixed; other += k == kNetOther;
        }
        IOLockUnlock(gStaLock);
        IOLog("s9wifi: station: the list: %u open, %u WPA2, %u WPA2 and more, %u this driver can't join\n", open, wpa2, both, other);
        IOLog("s9wifi: station: scan %u: %s, %u ms, status %u: %u networks (%u on 2.4 GHz, %u on 5 GHz); %u in the list\n", gRun.scans,
              gScan.done ? "done" : "NOT done", (unsigned) ((now - scanBegan) / 1000), gScan.status, gScan.distinct, gScan.band2, gScan.band5,
              gBssCount);
      }
      if (gEv) gEv->scan_done();
    }
    if (gJoin == kJoinUp && now >= nextLook) {   // the signal and the rate, for the status bar
      nextLook = now + (s9Dark(kDarkPolls) ? 60000000 : 3000000);
      uint8_t scb[12] = {}, spec[4] = {};
      uint32_t rate = 0;
      const int sr = ioctl(127, scb, sizeof scb, scb, sizeof scb);   // WLC_GET_RSSI
      const int rr = ioctl(12, &rate, 4, &rate, 4);                  // WLC_GET_RATE, in 500 kbit/s
      const int cr = iovarGet("chanspec", spec, sizeof spec);
      int32_t rssi = 0;
      memcpy(&rssi, scb, 4);
      IOLockLock(gStaLock);
      const bool up = gSta.state == S9WL_UP;
      if (up) {
        if (!sr && rssi < 0 && rssi > -120) gSta.rssi = (int16_t) rssi;
        if (!rr) gSta.rate = rate / 2;
        if (!cr) { const uint16_t cs = (uint16_t) (spec[0] | spec[1] << 8); gSta.channel = controlChannel(cs); gSta.band5 = (cs & 0xc000) == 0xc000; }
      }
      const int16_t level = gSta.rssi;
      IOLockUnlock(gStaLock);
      if (up && level && (level - told >= 3 || told - level >= 3)) { told = level; if (gEv) gEv->link_update(); }
    }
    if (now >= nextLine) {
      nextLine = now + 60000000;
      uint32_t in = 0, out = 0, dropped = 0;
      s9_wifi_net_counts(&in, &out, &dropped);
      IOLog("s9wifi: station: radio %s, %s; joins %u (%u ok, %u wrong key), lost %u, scans %u; frames in %u out %u, dropped %u/%u; rekeys %u\n",
            on ? "on" : "off", gJoin == kJoinUp ? "joined" : gJoin == kJoinIdle ? "not joined" : "joining", gRun.joins, gRun.ok, gRun.badKeys,
            gRun.losses, gRun.scans, in, out, dropped, gTxDrops, gWpa.group);
    }
    // Dark: the chip sleeps between beacons and the access point holds its frames; lit, it stays awake, as it always did
    const uint32_t save = gJoin != kJoinUp ? 0 : s9Dark(kDarkWifiMax) ? 1 : s9Dark(kDarkWifi) ? 2 : 0;
    if (on && !joining && !scanning && save != powerSave) {
      uint32_t v = save;
      const int r = ioctl(86, &v, 4, nullptr, 0);                    // WLC_SET_PM: 0 awake, 1 PM_MAX, 2 PM_FAST
      IOLog("s9wifi: station: power saving %u -> %u (%d)\n", powerSave, save, r);
      powerSave = save;
    }
    if (now < gBusyUntil || (gJoin != kJoinIdle && gJoin != kJoinUp)) IOSleep(1);
    else s9DarkSleep(kDarkPolls, gJoin == kJoinUp ? 4 : on ? 10 : 50, on ? 20 : 200);
  }
}

void wifiThread(void *, wait_result_t)
{
  int stage = 0;
  PE_parse_boot_argn("s9wifi", &stage, sizeof stage);
  IOSleep(2000);
  if (!gGcc.open(kGcc, kGccSize) || !gNorth.open(kTlmmNorth + 0x1000 * kWlRegOn, 0x1000) ||
      !gSouth.open(kTlmmSouth + 0x1000 * kPerst, 0x3000) || !gParf.open(kParf, kParfSize) || !gPhy.open(kPhy, kPhySize) ||
      !gDbi.open(kDbi, kDbiSize) || !gConf.open(kConf, kConfSize)) {
    IOLog("s9wifi: no mapping\n");
    return;
  }
  IOLog("s9wifi: stage %d\n", stage);
  logPin("as left", kPerst, "PERST#");
  logPin("as left", kClkReq, "CLKREQ#");
  logPin("as left", kWake, "WAKE#");
  logPin("as left", kWlRegOn, "WL_REG_ON");
  logGcc("as left");
  logBlocks("as left");
  if (stage >= 2) {
    const uint32_t id = linkUp();
    logBlocks("after");
    if (id == 0x441f14e4u) IOLog("s9wifi: BCM4361 found (14e4:441f)\n");
    if (id && id != 0xffffffffu && stage >= 3) bars();
    // iOS 27 (24B156): launchd mounts Data from #30, well after this thread starts, so wait (100 ms polls, up to 300 s) for the
    // firmware to be reachable. On 21H461 the kernel mounted Data before this ran.
    if (id == 0x441f14e4u && stage >= 4) {
      unsigned waited = 0;
      for (;; waited++) {
        vfs_context_t ctx = vfs_context_create(nullptr);
        vnode_t vp = nullptr;
        const bool found = ctx && !vnode_lookup(kFwPath, 0, &vp, ctx);
        if (vp) vnode_put(vp);
        if (ctx) vfs_context_rele(ctx);
        if (found || waited >= 3000) break;
        IOSleep(100);
      }
      IOLog("s9wifi: firmware %s after %u.%u s\n", waited >= 3000 ? "not found" : "reachable", waited / 10, waited % 10);
    }
    if (id == 0x441f14e4u && stage >= 4) firmware();
    if (gShared && stage >= 5) msgbuf();
    if (gShared && stage == 6 && gIoctlBuf.pa) join();
    if (gShared && stage >= 7 && gScratch.pa) station();   // for good
  }
  native_s9_ufs_log_flush();
  IOLog("s9wifi: done\n");
}

}  // namespace

// ---- what Sdm845WifiNet.cpp calls (S9Wifi.h) ----
extern "C" void s9wl_set_events(const s9wl_events *events) { gEv = events; }
extern "C" uint64_t s9wl_uptime_us(void) { return nowUs(); }
extern "C" void s9wl_status_get(s9wl_status *status)
{
  IOLockLock(gStaLock);
  *status = gSta;
  IOLockUnlock(gStaLock);
}
extern "C" unsigned s9wl_bss_count(void) { return gBssCount; }
extern "C" bool s9wl_bss_get(unsigned index, s9wl_bss *bss)
{
  IOLockLock(gStaLock);
  const bool ok = index < gBssCount;
  if (ok) *bss = gBss[index];
  IOLockUnlock(gStaLock);
  return ok;
}
extern "C" bool s9wl_can_join(const s9wl_bss *bss)
{
  unsigned group;
  return networkKind(*bss, &group) != kNetOther;
}
extern "C" bool s9wl_scan_held(void)
{
  IOLockLock(gStaLock);
  const bool ok = gBssCount && gSta.state != S9WL_OFF;
  if (ok) gCmd.held = true;
  IOLockUnlock(gStaLock);
  return ok;
}
extern "C" int s9wl_scan(const uint8_t *ssid, unsigned length)
{
  IOLockLock(gStaLock);
  const bool on = gSta.state != S9WL_OFF;
  if (on) {
    gCmd.scanLen = (uint8_t) (ssid && length <= 32 ? length : 0);
    if (gCmd.scanLen) memcpy(gCmd.scanSsid, ssid, gCmd.scanLen);
    gCmd.scan = true;
  }
  IOLockUnlock(gStaLock);
  return on ? 0 : ENETDOWN;
}
// PBKDF2-HMAC-SHA1, 4096 rounds, the network's name as the salt (802.11i H.4)
extern "C" void s9wl_derive_pmk(const uint8_t *passphrase, unsigned passLength, const uint8_t *ssid, unsigned length, uint8_t pmk[32])
{
  for (uint8_t block = 1; block <= 2; block++) {
    const uint8_t index[4] = {0, 0, 0, block};
    const uint8_t *first[2] = {ssid, index};
    const size_t firstLens[2] = {length, 4};
    uint8_t u[20], sum[20];
    hmacSha1(passphrase, passLength, first, firstLens, 2, u);
    memcpy(sum, u, 20);
    for (int round = 1; round < 4096; round++) {
      const uint8_t *parts[1] = {u};
      const size_t lens[1] = {20};
      uint8_t next[20];
      hmacSha1(passphrase, passLength, parts, lens, 1, next);
      memcpy(u, next, 20);
      for (int i = 0; i < 20; i++) sum[i] ^= u[i];
    }
    memcpy(pmk + (block - 1) * 20, sum, block == 1 ? 20 : 12);
    bzero(u, sizeof u);
    bzero(sum, sizeof sum);
  }
}
extern "C" int s9wl_connect(const uint8_t *ssid, unsigned length, const uint8_t *bssid, const uint8_t *key)
{
  if (!length || length > 32) return EINVAL;
  IOLockLock(gStaLock);
  const bool on = gSta.state != S9WL_OFF;
  if (on) {
    memcpy(gCmd.ssid, ssid, length);
    gCmd.ssidLen = (uint8_t) length;
    gCmd.hasBssid = bssid != nullptr;
    if (bssid) memcpy(gCmd.bssid, bssid, 6);
    gCmd.keyed = key != nullptr;
    if (key) memcpy(gCmd.pmk, key, 32); else bzero(gCmd.pmk, 32);
    gCmd.connect = true;
    gCmd.disconnect = false;
    // The old link is gone from iOS's view from here on
    bzero(&gSta, sizeof gSta);
    gSta.state = S9WL_ASSOC;
    gSta.ssid_len = (uint8_t) length;
    memcpy(gSta.ssid, ssid, length);
    gSta.keyed = key != nullptr;
  }
  IOLockUnlock(gStaLock);
  return on ? 0 : ENETDOWN;
}
extern "C" void s9wl_disconnect(void)
{
  IOLockLock(gStaLock);
  gCmd.connect = false;
  bzero(gCmd.pmk, sizeof gCmd.pmk);
  gCmd.disconnect = true;
  if (gSta.state != S9WL_OFF) { bzero(&gSta, sizeof gSta); gSta.state = S9WL_IDLE; }
  IOLockUnlock(gStaLock);
}
extern "C" void s9wl_power(bool on)
{
  IOLockLock(gStaLock);
  gCmd.power = true;
  gCmd.powerOn = on;
  if (!on) {
    gCmd.connect = gCmd.scan = false;
    bzero(gCmd.pmk, sizeof gCmd.pmk);
    bzero(&gSta, sizeof gSta);   // S9WL_OFF
  } else if (gRadioReady && gSta.state == S9WL_OFF) gSta.state = S9WL_IDLE;
  IOLockUnlock(gStaLock);
}
extern "C" bool s9wl_tx(const uint8_t *frame, size_t length)
{
  if (gJoin != kJoinUp) return false;
  gBusyUntil = nowUs() + 200000;
  return txFrame(frame, length);
}

extern "C" void native_s9_wifi_start(void)
{
  int stage = 0;
  if (!PE_parse_boot_argn("s9wifi", &stage, sizeof stage)) stage = 0;
  gStation = stage >= 7;
  if (gStation) stationMac();
  s9_wifi_net_early(gStation, gMac);
  if (stage <= 0) return;
  if (gStation && !stationInit()) { IOLog("s9wifi: station: no memory\n"); return; }
  thread_t thread = nullptr;
  if (kernel_thread_start(wifiThread, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
}
