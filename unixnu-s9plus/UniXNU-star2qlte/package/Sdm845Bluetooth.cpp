// Bluetooth on the S9+, first layer (2026-12-14): a read-only look at what UEFI leaves for the BCM4361's Bluetooth half, before
// any driver. The plan is in HANDOFF-ios27-usable.md ("Bluetooth: the path"): iOS 27's bluetoothd opens /dev/uart.bluetooth, so the
// kernel needs a UART over QUP SE6 published through IOSerialFamily, with the chip powered by BT_REG_ON.
//
// The hardware (README "Bluetooth", linux-s9plus patch 0007; U-Boot's pinctrl-sdm845.c, clock-sdm845.c and serial_msm_geni.c):
//   - QUP wrapper 0 serial engine 6 at 0x898000, 4-wire UART on TLMM 45-48 (EAST tile, function 1 = qup6)
//   - BT_REG_ON: PM8998 GPIO 3 (SPMI SID 0, peripheral 0xC2); BT_WAKE TLMM 136 and HOST_WAKE TLMM 108 (NORTH tile)
//   - GCC: vote register 0x5200c, wrapper 0 M AHB bit 6, S AHB bit 7, core bit 8, core 2x bit 9, SE6 bit 16; SE6's branch 0x17750
//     and its RCG 0x17754 (CMD, CFG +4)
//
// bt1 (2026-12-14): UEFI leaves it all off: no wrapper 0 vote (GCC 0x5200c 0x10800000), SE6's branch off, pins 45-48 plain GPIOs
// (function 0, pulled down), PM8998 GPIO 3 an input (mode 0, en 0x80), so nothing drives BT_REG_ON.
// s9bt=2 also votes wrapper 0's M AHB and S AHB and SE6's clocks on, as the touch probe does for wrapper 1 (U-Boot's bits; the
// vote register is the apps processor's own; read-modify-write of those three bits only), waits up to 10 ms for SE6's branch to run, then reads the engine as below.
// s9bt=3 also runs seUart's loopback (below); s9bt=4 talks to the chip instead (btChip, [7] 1 if HCI_Reset completed). native_bt_probe[6]: the loopback's matched bytes (6 is all), negative if not run.
// s9bt=1 (from native_legacy_display_late_probe): logs "s9bt:" lines and writes nothing. The engine's registers are read only when
// wrapper 0's AHB clocks are voted on, since a read with them off can stall the bus.
// native_bt_probe: [0] stage (1 GCC read, 2 pins read, 3 PMIC read, 4 engine read; negative: what failed), [1] GCC vote, [2] SE6
// branch, [3] engine FW_REVISION_RO (0 if not read), [4] PM8998 GPIO 3 EN_CTL, [5] its RT_STS.
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <IOKit/IOLocks.h>
#include <kern/clock.h>
#include <libkern/crypto/aes.h>
#include <sys/kern_control.h>
#include <sys/kpi_mbuf.h>
#include <sys/proc.h>
#include <skywalk/os_skywalk.h>
#include <kern/thread.h>
#include <pexpert/pexpert.h>
#include "S9Dark.h"

extern "C" {
volatile int32_t native_bt_probe[8];
extern const uint8_t s9_bt_hcd[], s9_bt_hcd_end[];   // bcm4361B2_murata.hcd, packed at build time (out/firmware)
}

namespace {
constexpr uint64_t kGcc = 0x00100000, kTlmmEast = 0x03500000, kTlmmNorth = 0x03900000, kSe6 = 0x00898000;
constexpr uint64_t kSpmiCore = 0x0c440000, kSpmiObserver = 0x0e600000;
constexpr unsigned kVote = 0x5200c, kCbcrSe6 = 0x17750, kRcgSe6 = 0x17754;
constexpr uint32_t kVoteMAhb = 1u << 6, kVoteSAhb = 1u << 7, kVoteSe6 = 1u << 16;
constexpr uint32_t kVoteCore = 1u << 8, kVoteCore2x = 1u << 9;   // Linux's gcc-sdm845 bits, from memory: logged, never written

volatile uint32_t *mapRange(uint64_t pa, uint64_t bytes, IOMemoryMap **map)
{
  IODeviceMemory *d = IODeviceMemory::withRange(pa, bytes);
  *map = d ? d->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
  OSSafeReleaseNULL(d);
  return *map ? reinterpret_cast<volatile uint32_t *>((*map)->getVirtualAddress()) : nullptr;
}
uint32_t rd(volatile uint32_t *base, unsigned off) { return base[off / 4]; }

// One TLMM pin's CFG, IN_OUT, INTR_CFG and INTR_STATUS (0x1000 a pin, from the tile's base)
void logPin(uint64_t tile, unsigned pin, const char *name)
{
  IOMemoryMap *map = nullptr;
  volatile uint32_t *p = mapRange(tile + 0x1000ull * pin, 0x1000, &map);
  if (!p) {IOLog("s9bt: pin %u (%s): no map\n", pin, name); return;}
  const uint32_t cfg = rd(p, 0), io = rd(p, 4);
  IOLog("s9bt: pin %u (%s): cfg %#x (func %u, pull %u, drive %u mA, oe %u) io %#x (in %u, out %u) intr cfg %#x status %#x\n", pin,
        name, cfg, (cfg >> 2) & 15, cfg & 3, 2 * (((cfg >> 6) & 7) + 1), (cfg >> 9) & 1, io, io & 1, (io >> 1) & 1, rd(p, 8),
        rd(p, 12));
  map->release();
}

// SPMI, read only, as Sdm845Buttons.cpp: the observer channel of (sid, pid) from the arbiter's map, and one extended read
struct Channel { IOMemoryMap *map; volatile uint32_t *regs; int number; };
Channel findChannel(volatile uint32_t *core, unsigned sid, unsigned pid)
{
  Channel c = {nullptr, nullptr, -1};
  const bool v5 = core[0] >= 0x50000000u;
  const unsigned mapAt = v5 ? 0x900 : 0x800, count = v5 ? 512 : 128;
  for (unsigned i = 0; i < count && c.number < 0; ++i) {
    const uint32_t v = core[(mapAt + 4 * i) / 4];
    if (((v >> 16) & 0xf) == sid && ((v >> 8) & 0xff) == pid) c.number = (int) i;
  }
  if (c.number < 0) return c;
  const uint64_t at = kSpmiObserver + (v5 ? 0x80ull : 0x8000ull) * (unsigned) c.number;
  volatile uint32_t *page = mapRange(at & ~0xfffull, 0x1000, &c.map);
  c.regs = page ? page + (at & 0xfff) / 4 : nullptr;
  return c;
}
int readByte(const Channel &c, unsigned off)
{
  if (!c.regs) return -1;
  c.regs[0x4 / 4] = 0;
  c.regs[0x0 / 4] = 1u << 27 | (off & 0xff) << 4;
  __asm__ volatile("dsb sy" ::: "memory");
  uint32_t status = 0;
  for (unsigned i = 0; i < 2000 && !status; ++i) {
    status = c.regs[0x8 / 4];
    if (!status) IODelay(1);
  }
  return status == 1 ? (int) (c.regs[0x18 / 4] & 0xff) : -(int) (0x100 | status);
}

void wr(volatile uint32_t *base, unsigned off, uint32_t v) { base[off / 4] = v; __asm__ volatile("dsb sy" ::: "memory"); }

// SE6's clock: the rate of one RCG setting (clk-rcg2: source 0 TCXO 19.2 MHz, 1 GPLL0 600 MHz, 6 GPLL0 even 300 MHz; half-integer
// divider in bits 4:0; dual-edge M/N when the mode bits 13:12 are set, N register holding ~(N - M))
uint64_t rcgRate(uint32_t cfg, uint32_t m, uint32_t nn)
{
  const unsigned source = (cfg >> 8) & 7, hid = cfg & 0x1f, mode = (cfg >> 12) & 3;
  uint64_t rate = source == 0 ? 19200000ULL : source == 1 ? 600000000ULL : source == 6 ? 300000000ULL : 0;
  if (hid) rate = rate * 2 / (hid + 1);
  m &= 0xffff;
  if (mode && m) {
    const uint32_t n = ((~nn) & 0xffff) + m;
    rate = n ? rate * m / n : 0;
  }
  return rate;
}

int btChip(volatile uint32_t *se);

// s9bt=3: SE6 as a 115200 8N1 UART in internal loopback (SE_UART_LOOPBACK_CFG 3: TX to RX, RFR to CTS), the pins untouched
// (they stay plain GPIOs, so nothing leaves the SoC). Sends 6 bytes (an HCI_Reset command and 0x55 0xaa) and reads them back.
// U-Boot's serial_msm_geni.c and Linux's geni-se/qcom_geni_serial: FIFO mode, one byte a FIFO word (packing 0xf/0).
// The clock: a DFS level whose rate is a multiple of 115200 x oversampling if the RCG is in DFS mode; if not, the RCG is
// set to 7.3728 MHz (GPLL0 even x 384/15625, U-Boot's ftbl_gcc_qupv3_wrap0_s0_clk_src). Returns the bytes that matched.
int seUart(volatile uint32_t *se, bool loopback, bool chip)
{
  enum : unsigned {
    FORCE_DEFAULT = 0x20, OUTPUT_CTRL = 0x24, CGC_CTRL = 0x28, GENI_STATUS = 0x40, SER_M_CLK_CFG = 0x48, SER_S_CLK_CFG = 0x4c,
    CLK_SEL = 0x7c, LOOPBACK = 0x22c, BYTE_GRAN = 0x254, DMA_MODE_EN = 0x258, TX_TRANS_CFG = 0x25c, TX_PACKING_CFG0 = 0x260,
    TX_PACKING_CFG1 = 0x264, TX_WORD_LEN = 0x268, TX_STOP_BIT_LEN = 0x26c, TX_TRANS_LEN = 0x270, RX_TRANS_CFG = 0x280,
    RX_PACKING_CFG0 = 0x284, RX_PACKING_CFG1 = 0x288, RX_WORD_LEN = 0x28c, RX_STALE_CNT = 0x294, TX_PARITY_CFG = 0x2a4,
    RX_PARITY_CFG = 0x2a8, M_CMD0 = 0x600, M_CMD_CTRL = 0x604, M_IRQ_STATUS = 0x610, M_IRQ_CLEAR = 0x618, S_CMD0 = 0x630,
    S_CMD_CTRL = 0x634, S_IRQ_STATUS = 0x640, S_IRQ_CLEAR = 0x648, TX_FIFOn = 0x700, RX_FIFOn = 0x780, TX_FIFO_STATUS = 0x800,
    RX_FIFO_STATUS = 0x804, RX_WATERMARK = 0x810, RX_RFR_WATERMARK = 0x814, DMA_TX_IRQ_CLR = 0xc44, DMA_RX_IRQ_CLR = 0xd44,
    GSI_EVENT_EN = 0xe18, SE_IRQ_EN = 0xe1c, DMA_GENERAL_CFG = 0xe30,
  };
  constexpr uint32_t kBaud = 115200;

  // Oversampling: 32, halved from QUP 2.5 (wrapper 0's HW_VER, geniqup@8c0000 + 4)
  IOMemoryMap *qupMap = nullptr;
  volatile uint32_t *qup = mapRange(0x008c0000, 0x1000, &qupMap);
  const uint32_t qupVer = qup ? rd(qup, 4) : 0;
  if (qupMap) qupMap->release();
  const uint32_t over = qupVer >= 0x20050000 ? 16 : 32, want = kBaud * over;

  IOMemoryMap *gccMap = nullptr;
  volatile uint32_t *gcc = mapRange(kGcc, 0x83000, &gccMap);
  if (!gcc) {IOLog("s9bt: loopback: no GCC map\n"); return -1;}
  const uint32_t dfsr = rd(gcc, kRcgSe6 + 0x14);
  unsigned level = 0;
  uint64_t rate = 0;
  if (dfsr & 1) {
    // DFS: the engine's CLK_SEL picks one of 8 levels (CFG/M/N at +0x1c/+0x5c/+0x9c)
    unsigned best = 8;
    uint64_t bestRate = 0, bestErr = ~0ull;
    for (unsigned l = 0; l < 8; ++l) {
      const uint64_t r = rcgRate(rd(gcc, kRcgSe6 + 0x1c + 4 * l), rd(gcc, kRcgSe6 + 0x5c + 4 * l), rd(gcc, kRcgSe6 + 0x9c + 4 * l));
      IOLog("s9bt: loopback: se6 dfs level %u: cfg %#x m %#x n %#x -> %llu Hz\n", l, rd(gcc, kRcgSe6 + 0x1c + 4 * l),
            rd(gcc, kRcgSe6 + 0x5c + 4 * l), rd(gcc, kRcgSe6 + 0x9c + 4 * l), r);
      if (r < want) continue;
      const uint64_t div = (r + want / 2) / want, err = r > div * want ? r - div * want : div * want - r;
      if (div && div <= 0xfff && err * 1000 / r < bestErr) {bestErr = err * 1000 / r; best = l; bestRate = r;}
    }
    if (best == 8) {IOLog("s9bt: loopback: no DFS level reaches %u Hz\n", want); gccMap->release(); return -2;}
    level = best;
    rate = bestRate;
  } else {
    // Not DFS: GPLL0 even, pre-divider 1, M 384, N 15625 (N register ~(N - M), D ~N), dual-edge, then the update bit
    wr(gcc, kRcgSe6 + 8, 384);
    wr(gcc, kRcgSe6 + 0xc, ~(15625u - 384u) & 0xffff);
    wr(gcc, kRcgSe6 + 0x10, ~15625u & 0xffff);
    uint32_t cfg = rd(gcc, kRcgSe6 + 4) & ~(0x1fu | (7u << 8) | (3u << 12) | (1u << 20));
    wr(gcc, kRcgSe6 + 4, cfg | 1u | (6u << 8) | (2u << 12));
    wr(gcc, kRcgSe6, rd(gcc, kRcgSe6) | 1);
    unsigned i = 0;
    while ((rd(gcc, kRcgSe6) & 1) && i++ < 1000) IODelay(1);
    rate = rcgRate(rd(gcc, kRcgSe6 + 4), rd(gcc, kRcgSe6 + 8), rd(gcc, kRcgSe6 + 0xc));
    IOLog("s9bt: loopback: se6 rcg set: cmd %#x cfg %#x m %#x n %#x d %#x -> %llu Hz (update %s)\n", rd(gcc, kRcgSe6),
          rd(gcc, kRcgSe6 + 4), rd(gcc, kRcgSe6 + 8), rd(gcc, kRcgSe6 + 0xc), rd(gcc, kRcgSe6 + 0x10), rate,
          i > 1000 ? "timed out" : "done");
  }
  gccMap->release();
  const uint32_t div = (uint32_t) ((rate + want / 2) / want);
  if (!div) return -3;
  IOLog("s9bt: loopback: qup hw_ver %#x, oversampling %u, dfsr %#x, level %u at %llu Hz, divider %u -> %llu baud\n", qupVer, over,
        dfsr, level, rate, div, rate / (div * (uint64_t) over));

  // geni_se_init and FIFO mode, as the touch probe does for I2C
  wr(se, GSI_EVENT_EN, 0);
  wr(se, M_IRQ_CLEAR, ~0u);
  wr(se, S_IRQ_CLEAR, ~0u);
  wr(se, DMA_TX_IRQ_CLR, ~0u);
  wr(se, DMA_RX_IRQ_CLR, ~0u);
  wr(se, CGC_CTRL, rd(se, CGC_CTRL) | 0x7f);
  wr(se, DMA_GENERAL_CFG, rd(se, DMA_GENERAL_CFG) | 0xf);
  wr(se, OUTPUT_CTRL, 0x7f);
  wr(se, FORCE_DEFAULT, 1);
  wr(se, DMA_MODE_EN, rd(se, DMA_MODE_EN) & ~1u);
  wr(se, SE_IRQ_EN, 0);
  wr(se, RX_WATERMARK, 2);
  wr(se, RX_RFR_WATERMARK, 8);
  // The UART: loopback, CTS ignored, no parity, 8 bits, 1 stop bit, stale count 16 x 10 bits, one byte a FIFO word
  wr(se, LOOPBACK, loopback ? 3 : 0);
  wr(se, TX_TRANS_CFG, loopback ? 1u << 1 : 0);   // the chip: CTS honoured (hardware flow control)
  wr(se, 0x2ac, 0);   // SE_UART_MANUAL_RFR: RFR follows the RX FIFO
  wr(se, TX_PARITY_CFG, 0);
  wr(se, RX_TRANS_CFG, 0);
  wr(se, RX_PARITY_CFG, 0);
  wr(se, TX_WORD_LEN, 8);
  wr(se, RX_WORD_LEN, 8);
  wr(se, TX_STOP_BIT_LEN, 0);
  wr(se, RX_STALE_CNT, 160);
  wr(se, TX_PACKING_CFG0, 0xf);
  wr(se, TX_PACKING_CFG1, 0);
  wr(se, RX_PACKING_CFG0, 0xf);
  wr(se, RX_PACKING_CFG1, 0);
  wr(se, BYTE_GRAN, 0);
  wr(se, CLK_SEL, level);
  wr(se, SER_M_CLK_CFG, div << 4 | 1);
  wr(se, SER_S_CLK_CFG, div << 4 | 1);
  if (chip) return btChip(se);
  IOLog("s9bt: loopback: configured: status %#x m_clk %#x loopback %#x tx_fifo %#x rx_fifo %#x\n", rd(se, GENI_STATUS),
        rd(se, SER_M_CLK_CFG), rd(se, LOOPBACK), rd(se, TX_FIFO_STATUS), rd(se, RX_FIFO_STATUS));

  // Receive (secondary sequencer, UART_START_READ), then send
  wr(se, S_CMD0, 1u << 27);
  static const uint8_t out[6] = {0x01, 0x03, 0x0c, 0x00, 0x55, 0xaa};
  wr(se, TX_TRANS_LEN, sizeof out);
  wr(se, M_CMD0, 1u << 27);
  for (uint8_t b : out) wr(se, TX_FIFOn, b);
  unsigned waited = 0;
  while (!(rd(se, M_IRQ_STATUS) & 1) && waited < 200) {IODelay(50); ++waited;}
  const uint32_t mIrq = rd(se, M_IRQ_STATUS);
  // The bytes, as they arrive (87 us each); the stale count ends the transfer with RX_LAST
  uint8_t in[16];
  unsigned got = 0;
  for (unsigned i = 0; i < 400 && got < sizeof out; ++i) {
    const uint32_t st = rd(se, RX_FIFO_STATUS);
    for (uint32_t n = st & 0x1ffffff; n && got < sizeof in; --n) in[got++] = (uint8_t) rd(se, RX_FIFOn);
    if (got < sizeof out) IODelay(25);
  }
  int matched = 0;
  for (unsigned i = 0; i < sizeof out && i < got; ++i) matched += in[i] == out[i];
  IOLog("s9bt: loopback: tx done %s after %u us (m_irq %#x); got %u bytes: %02x %02x %02x %02x %02x %02x; %d of %u match; "
        "s_irq %#x status %#x rx_fifo %#x\n", mIrq & 1 ? "yes" : "no", waited * 50, mIrq, got, got > 0 ? in[0] : 0,
        got > 1 ? in[1] : 0, got > 2 ? in[2] : 0, got > 3 ? in[3] : 0, got > 4 ? in[4] : 0, got > 5 ? in[5] : 0, matched,
        (unsigned) sizeof out, rd(se, S_IRQ_STATUS), rd(se, GENI_STATUS), rd(se, RX_FIFO_STATUS));

  // Stop: cancel the read (S_GENI_CMD_CANCEL, bit 2; then abort, bit 1), loopback off, interrupts cleared
  wr(se, S_CMD_CTRL, 1u << 2);
  for (unsigned i = 0; i < 100 && (rd(se, GENI_STATUS) & (1u << 12)); ++i) IODelay(10);
  if (rd(se, GENI_STATUS) & (1u << 12)) wr(se, S_CMD_CTRL, 1u << 1);
  if (rd(se, GENI_STATUS) & 1) wr(se, M_CMD_CTRL, 1u << 1);
  IODelay(100);
  wr(se, LOOPBACK, 0);
  wr(se, M_IRQ_CLEAR, ~0u);
  wr(se, S_IRQ_CLEAR, ~0u);
  IOLog("s9bt: loopback: stopped: status %#x m_irq %#x s_irq %#x\n", rd(se, GENI_STATUS), rd(se, M_IRQ_STATUS),
        rd(se, S_IRQ_STATUS));
  return matched;
}

// s9bt=4: the chip itself (bt4). The UART configured as seUart does (no loopback, CTS honoured), then:
//  1. TLMM 45-48 to function 1 (qup6) as Linux's qup_uart6_4pin: CTS pull-down, RFR and TX no pull 2 mA, RX pull-up;
//     BT_WAKE (136) a GPIO output driven high (device-wakeup-gpios, active high), so the chip doesn't sleep
//  2. BT_REG_ON, PM8998 GPIO 3, through the apps processor's own (EE 0) SPMI channel: DIG_OUT_SRC (0x44) 0 (normal, low),
//     MODE (0x40) 1 (digital output), 20 ms low, then DIG_OUT_SRC 0x80 (high); 150 ms for the chip to come out of reset
//     (hci_bcm waits 100-120 ms). LV/MV GPIO as pinctrl-spmi-gpio writes it
//  3. HCI_Reset (01 03 0c 00): a Command Complete is 04 0e 04 01 03 0c 00. Then Read Local Version (01 01 10 00)
//  4. Afterwards everything goes back: BT_REG_ON low and an input again, BT_WAKE and the UART pins as they were
// U-Boot's spmi-msm.c: v5 has several APIDs for one PPID; the writable one has owner (cnfg 0x0c40a000 + 4 x apid, bits 2:0) 0, and
// its registers are at chnls 0x0c600000 + 0x10000 x apid (CMD0 0, CONFIG 4, STATUS 8, WDATA0 0x10, RDATA0 0x18).
struct RwChannel { IOMemoryMap *map; volatile uint32_t *regs; int apid; };
RwChannel ownChannel(unsigned sid, unsigned pid)
{
  RwChannel c = {nullptr, nullptr, -1};
  IOMemoryMap *coreMap = nullptr, *cnfgMap = nullptr;
  volatile uint32_t *core = mapRange(kSpmiCore, 0x1100, &coreMap), *cnfg = mapRange(0x0c40a000, 0x26000, &cnfgMap);
  if (core && cnfg) {
    for (unsigned i = 0; i < 512; ++i) {
      const uint32_t v = core[(0x900 + 4 * i) / 4];
      if (((v >> 16) & 0xf) != sid || ((v >> 8) & 0xff) != pid) continue;
      const uint32_t owner = cnfg[i] & 7;
      IOLog("s9bt: spmi sid %u pid %#x: apid %u owner ee %u\n", sid, pid, i, owner);
      if (owner == 0 && c.apid < 0) c.apid = (int) i;
    }
  }
  if (cnfgMap) cnfgMap->release();
  if (coreMap) coreMap->release();
  if (c.apid >= 0) c.regs = mapRange(0x0c600000ull + 0x10000ull * (unsigned) c.apid, 0x1000, &c.map);
  return c;
}
int spmiWrite(const RwChannel &c, unsigned off, uint8_t v)
{
  if (!c.regs) return -1;
  c.regs[0x4 / 4] = 0;
  c.regs[0x10 / 4] = v;
  c.regs[0x0 / 4] = 0u << 27 | (off & 0xff) << 4;   // extended register write long, one byte
  __asm__ volatile("dsb sy" ::: "memory");
  uint32_t status = 0;
  for (unsigned i = 0; i < 2000 && !status; ++i) {
    status = c.regs[0x8 / 4];
    if (!status) IODelay(1);
  }
  return status == 1 ? 0 : -(int) (0x100 | status);
}
int spmiRead(const RwChannel &c, unsigned off)
{
  if (!c.regs) return -1;
  c.regs[0x4 / 4] = 0;
  c.regs[0x0 / 4] = 1u << 27 | (off & 0xff) << 4;
  __asm__ volatile("dsb sy" ::: "memory");
  uint32_t status = 0;
  for (unsigned i = 0; i < 2000 && !status; ++i) {
    status = c.regs[0x8 / 4];
    if (!status) IODelay(1);
  }
  return status == 1 ? (int) (c.regs[0x18 / 4] & 0xff) : -(int) (0x100 | status);
}

// Sends n bytes and gathers what comes back for up to waitMs; returns the count received
unsigned seExchange(volatile uint32_t *se, const uint8_t *out, unsigned n, uint8_t *in, unsigned max, unsigned waitMs)
{
  wr(se, 0x618, ~0u);
  wr(se, 0x270, n);              // TX_TRANS_LEN
  wr(se, 0x600, 1u << 27);       // M_CMD0: UART_START_TX
  for (unsigned i = 0; i < n; ++i) wr(se, 0x700, out[i]);
  unsigned got = 0;
  for (unsigned t = 0; t < waitMs * 10; ++t) {
    for (uint32_t c = rd(se, 0x804) & 0x1ffffff; c && got < max; --c) in[got++] = (uint8_t) rd(se, 0x780);
    IODelay(100);
  }
  IOLog("s9bt: chip: sent %u bytes (tx %s, m_irq %#x, status %#x, tx_fifo %#x); got %u back\n", n, rd(se, 0x610) & 1 ? "done" :
        "not done", rd(se, 0x610), rd(se, 0x40), rd(se, 0x800), got);
  if (!(rd(se, 0x610) & 1)) wr(se, 0x604, 1u << 2);   // cancel a transfer CTS held up
  return got;
}
void logBytes(const char *what, const uint8_t *b, unsigned n)
{
  char line[3 * 40 + 1];
  unsigned at = 0;
  for (unsigned i = 0; i < n && i < 40; ++i) at += (unsigned) snprintf(line + at, sizeof line - at, "%02x ", b[i]);
  line[at] = 0;
  IOLog("s9bt: chip: %s: %u bytes: %s\n", what, n, line);
}

// One HCI command (H4: 01, opcode, length, parameters), fed to the 32-word TX FIFO as it drains, then the event that answers
// it: 04, event code, length, parameters. Returns the event's bytes, or 0 if none came in timeoutMs.
unsigned hciCommand(volatile uint32_t *se, uint16_t opcode, const uint8_t *params, unsigned length, uint8_t *in, unsigned max,
                    unsigned timeoutMs)
{
  const unsigned n = 4 + length;
  wr(se, 0x618, ~0u);
  wr(se, 0x270, n);
  wr(se, 0x600, 1u << 27);
  const uint8_t head[4] = {0x01, (uint8_t) opcode, (uint8_t) (opcode >> 8), (uint8_t) length};
  unsigned got = 0, spins = 0;
  for (unsigned i = 0; i < n; ++i) {
    while ((rd(se, 0x800) & 0x0fffffff) >= 28 && spins < 200000) {IODelay(10); ++spins;}
    wr(se, 0x700, i < 4 ? head[i] : params[i - 4]);
  }
  for (unsigned t = 0; t < timeoutMs * 20; ++t) {
    for (uint32_t c = rd(se, 0x804) & 0x1ffffff; c && got < max; --c) in[got++] = (uint8_t) rd(se, 0x780);
    if (got >= 3 && got >= 3u + in[2]) break;
    IODelay(50);
  }
  if (!(rd(se, 0x610) & 1)) wr(se, 0x604, 1u << 2);
  return got >= 3 && got >= 3u + in[2] ? got : 0;
}
bool commandComplete(const uint8_t *in, unsigned got, uint16_t opcode)
{
  return got >= 7 && in[0] == 0x04 && in[1] == 0x0e && in[4] == (uint8_t) opcode && in[5] == (uint8_t) (opcode >> 8) && in[6] == 0;
}
// btbcm_patchram: Download Minidriver (0xfc2e), 50 ms, each record of the .hcd (opcode, length, parameters) as a command,
// then 250 ms for the new firmware to start
int patchram(volatile uint32_t *se)
{
  const uint8_t *p = s9_bt_hcd, *end = s9_bt_hcd_end;
  if (end - p < 3) {IOLog("s9bt: patchram: no patch file in this kernel (out/firmware/bcm4361B2_murata.hcd)\n"); return -1;}
  uint8_t in[64];
  unsigned got = hciCommand(se, 0xfc2e, nullptr, 0, in, sizeof in, 500);
  if (!commandComplete(in, got, 0xfc2e)) {logBytes("download minidriver reply", in, got); return -2;}
  IOSleep(50);
  const uint64_t start = mach_absolute_time();
  unsigned records = 0;
  while (end - p >= 3) {
    const uint16_t opcode = (uint16_t) (p[0] | p[1] << 8);
    const unsigned length = p[2];
    if (end - p < 3 + (long) length) {IOLog("s9bt: patchram: record %u runs past the end\n", records); return -3;}
    got = hciCommand(se, opcode, p + 3, length, in, sizeof in, 500);
    if (!commandComplete(in, got, opcode)) {
      IOLog("s9bt: patchram: record %u (opcode %#x, %u bytes) failed\n", records, opcode, length);
      logBytes("its reply", in, got);
      return -4;
    }
    p += 3 + length;
    ++records;
  }
  uint64_t ns = 0;
  absolutetime_to_nanoseconds(mach_absolute_time() - start, &ns);
  IOLog("s9bt: patchram: %u records, %ld bytes in %llu ms\n", records, (long) (end - s9_bt_hcd), ns / 1000000);
  IOSleep(250);
  return (int) records;
}

void transportReady(volatile uint32_t *se);
void writeBdAddr(volatile uint32_t *se);

int btChip(volatile uint32_t *se)
{
  IOMemoryMap *eastMap = nullptr, *wakeMap = nullptr;
  volatile uint32_t *east = mapRange(kTlmmEast + 0x1000ull * 45, 0x4000, &eastMap);
  volatile uint32_t *wake = mapRange(kTlmmNorth + 0x1000ull * 136, 0x1000, &wakeMap);
  const RwChannel reg = ownChannel(0, 0xC0 + 3 - 1);
  if (!east || !wake || !reg.regs) {
    IOLog("s9bt: chip: missing a map (pins %d, bt-wake %d, writable BT_REG_ON channel %d); nothing done\n", !!east, !!wake,
          reg.apid);
    if (eastMap) eastMap->release();
    if (wakeMap) wakeMap->release();
    if (reg.map) reg.map->release();
    return -10;
  }
  uint32_t savedPins[4], savedWake[2];
  for (unsigned i = 0; i < 4; ++i) savedPins[i] = east[0x400 * i];
  savedWake[0] = wake[0];
  savedWake[1] = wake[1];
  const int savedMode = spmiRead(reg, 0x40), savedSrc = spmiRead(reg, 0x44);
  IOLog("s9bt: chip: bt_reg_on apid %d: mode %#x out_src %#x en %#x\n", reg.apid, savedMode, savedSrc, spmiRead(reg, 0x46));

  // 1. Pins: CTS func 1 pull-down, RFR/TX func 1 no pull, RX func 1 pull-up (2 mA); BT_WAKE output high
  static const uint32_t uartCfg[4] = {1u << 2 | 1, 1u << 2, 1u << 2, 1u << 2 | 3};
  for (unsigned i = 0; i < 4; ++i) wr(east, 0x1000 * i, uartCfg[i]);
  wr(wake, 4, 1u << 1);
  wr(wake, 0, 1u << 9);
  // Receiving from here on (secondary sequencer: UART_START_READ)
  wr(se, 0x630, 1u << 27);
  // 2. Power: low (an output), 20 ms, high, 150 ms
  int e1 = spmiWrite(reg, 0x44, 0x00), e2 = spmiWrite(reg, 0x40, 0x01);
  IODelay(20000);
  const int e3 = spmiWrite(reg, 0x44, 0x80);
  IOLog("s9bt: chip: pins muxed (cfg %#x %#x %#x %#x), bt-wake %#x/%#x; bt_reg_on writes %d %d %d: mode %#x out_src %#x "
        "rt_sts %#x\n", east[0], east[0x400], east[0x800], east[0xc00], wake[0], wake[1], e1, e2, e3, spmiRead(reg, 0x40),
        spmiRead(reg, 0x44), spmiRead(reg, 0x10));
  IOSleep(150);
  // Anything the chip sent on its own after reset
  uint8_t in[64];
  unsigned got = 0;
  for (uint32_t c = rd(se, 0x804) & 0x1ffffff; c && got < sizeof in; --c) in[got++] = (uint8_t) rd(se, 0x780);
  if (got) logBytes("unprompted", in, got);
  // 3. HCI_Reset, then Read Local Version Information
  static const uint8_t reset[4] = {0x01, 0x03, 0x0c, 0x00}, version[4] = {0x01, 0x01, 0x10, 0x00};
  static const uint8_t complete[7] = {0x04, 0x0e, 0x04, 0x01, 0x03, 0x0c, 0x00};
  got = seExchange(se, reset, sizeof reset, in, sizeof in, 300);
  logBytes("hci_reset reply", in, got);
  int ok = got >= 7;
  for (unsigned i = 0; ok && i < 7; ++i) ok = in[i] == complete[i];
  IOLog("s9bt: chip: HCI_Reset %s\n", ok ? "COMPLETE (the chip answers)" : got ? "answered, not as expected" : "no answer");
  if (ok) {
    got = seExchange(se, version, sizeof version, in, sizeof in, 100);
    logBytes("read_local_version reply", in, got);
    if (got >= 15 && in[1] == 0x0e)
      IOLog("s9bt: chip: hci version %u revision %#x lmp version %u manufacturer %#x lmp subversion %#x\n", in[7],
            in[8] | in[9] << 8, in[10], in[11] | in[12] << 8, in[13] | in[14] << 8);
  }
  uint32_t level = 0;
  PE_parse_boot_argn("s9bt", &level, sizeof level);
  if (ok && level >= 5 && patchram(se) > 0) {
    // The patched firmware: HCI_Reset again, its version and its name (Read Local Name, 0x0c14: 248 bytes)
    uint8_t ev[300];
    unsigned n = hciCommand(se, 0x0c03, nullptr, 0, ev, sizeof ev, 1000);
    IOLog("s9bt: chip: patched: HCI_Reset %s\n", commandComplete(ev, n, 0x0c03) ? "complete" : "failed");
    n = hciCommand(se, 0x1001, nullptr, 0, ev, sizeof ev, 500);
    if (commandComplete(ev, n, 0x1001) && n >= 15)
      IOLog("s9bt: chip: patched: hci version %u revision %#x lmp subversion %#x\n", ev[7], ev[8] | ev[9] << 8, ev[13] | ev[14] << 8);
    n = hciCommand(se, 0x0c14, nullptr, 0, ev, sizeof ev, 500);
    if (commandComplete(ev, n, 0x0c14)) {
      char name[249] = {};
      for (unsigned i = 0; i < 248 && 7 + i < n && ev[7 + i]; ++i) name[i] = (char) ev[7 + i];
      IOLog("s9bt: chip: patched: name \"%s\"\n", name);
      native_bt_probe[7] = 2;
    }
  }
  // s9bt=6: the chip stays on, patched, for bluetoothd (the transport below): its address set, the RFR watermark raised
  if (level >= 6 && native_bt_probe[7] == 2) {
    writeBdAddr(se);
    wr(se, 0x814, 30);   // RX_RFR_WATERMARK: 30 of the 32 words before RFR holds the chip
    eastMap->release();
    wakeMap->release();
    reg.map->release();
    transportReady(se);
    return 3;
  }
  // 4. Back as it was: the read stopped, BT_REG_ON low and its old mode, the pins and BT_WAKE restored
  wr(se, 0x634, 1u << 2);
  IODelay(1000);
  spmiWrite(reg, 0x44, savedSrc >= 0 ? (uint8_t) savedSrc : 0);
  spmiWrite(reg, 0x40, savedMode >= 0 ? (uint8_t) savedMode : 0);
  for (unsigned i = 0; i < 4; ++i) wr(east, 0x1000 * i, savedPins[i]);
  wr(wake, 0, savedWake[0]);
  wr(wake, 4, savedWake[1]);
  IOLog("s9bt: chip: restored: bt_reg_on mode %#x out_src %#x; pins %#x %#x %#x %#x; bt-wake %#x\n", spmiRead(reg, 0x40),
        spmiRead(reg, 0x44), east[0], east[0x400], east[0x800], east[0xc00], wake[0]);
  eastMap->release();
  wakeMap->release();
  reg.map->release();
  return ok ? 1 : 0;
}

// ---- s9bt=6: the transport bluetoothd uses (HANDOFF-ios27-usable.md, "what 24B156's bluetoothd wants") ----
// bluetoothd's H4 transport (transport-encoding 1) connects a kernel-control socket to com.apple.uart.sk.bluetooth, sets a
// channel spec (setsockopt 0x800c5414: buffer size, TX and RX slots), gets a Skywalk channel's UUID (getsockopt 0x40105412),
// opens it with os_channel_create, then reads and sets termios (0x40487413 TIOCGETA, 0x80485414 TIOCSETA). The channel is a
// kernel-pipe nexus (as if_utun.c's): TX slots go out of SE6 as they are; bytes from SE6 fill RX slots. The RX side is polled
// (1 ms after traffic, 10 ms when quiet); hardware flow control holds the chip while the FIFO is full.
// The service "bluetooth" carries transport-encoding 1, transport-speed 115200 and local-mac-address: the boot-arg
// s9btmac=<12 hex digits> if given, else 02:53:39:42:54:01 (locally administered). The chip is given the same address
// (Broadcom Write BD_ADDR, 0xfc01). The address is never logged.
constexpr unsigned kRxRing = 16384;
struct Transport {
  volatile uint32_t *se;
  volatile bool ready;
  IOLock *txLock, *rxLock, *ringLock;
  uint8_t *rx;             // kRxRing bytes, allocated: the kernel's __DATA has no 16 KiB to spare (fileset_layout.py)
  unsigned head, tail;
  kern_channel_ring_t txRing, rxRing;
  kern_pbufpool_t rxPool;
  nexus_controller_t ncd;
  uuid_t provUuid, nxUuid;
  bool instance;
  kern_ctl_ref ctl;
  uint8_t mac[6];
  uint32_t speed;
  uint64_t txBytes, rxBytes, dropped;
};
Transport gT;

void transportMac(void)
{
  static const uint8_t fallback[6] = {0x02, 0x53, 0x39, 0x42, 0x54, 0x01};
  char hex[16] = {};
  bool ok = PE_parse_boot_arg_str("s9btmac", hex, sizeof hex);
  for (unsigned i = 0; ok && i < 12; ++i) {
    const char c = hex[i];
    const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (v < 0) ok = false; else gT.mac[i / 2] = (uint8_t) (gT.mac[i / 2] << 4 | v);
  }
  if (!ok) memcpy(gT.mac, fallback, 6);
  IOLog("s9bt: transport: address from %s\n", ok ? "s9btmac" : "the built-in default");
}

void writeBdAddr(volatile uint32_t *se)
{
  uint8_t le[6], ev[32];
  for (unsigned i = 0; i < 6; ++i) le[i] = gT.mac[5 - i];
  const unsigned n = hciCommand(se, 0xfc01, le, 6, ev, sizeof ev, 500);
  IOLog("s9bt: transport: write bd_addr %s\n", commandComplete(ev, n, 0xfc01) ? "complete" : "failed");
}

// The HCI trace (s9bttrace=0 turns it off): command opcodes, event codes, status bytes and which pairing (SMP) or attribute (ATT)
// message passed. Never an address, a name, a key or attribute data. Scan reports, scan settings and completed-packet counts are left out.
// 2026-12-22 (uw34): a mouse connected, then bluetoothd waited forever for one event; bluetoothd's own log doesn't show which.
struct HciTrace { bool on; unsigned lines, have, need; uint8_t b[32]; };
HciTrace gRxTrace, gTxTrace;

// Which addresses the phone's side of a legacy pairing used (2026-12-22, uw35: the mouse answered "confirm value failed"). The confirm value
// is c1(TK, rand, request, response, both addresses and their types); with TK 0 ("Just Works") it can be worked out here from what crosses
// the UART, once per candidate address. Only the name of the candidate that fits is logged. Kept in memory for the length of a pairing.
struct PairCheck {
  uint8_t asked[6], accepted[6], onAir[6], peer[6];   // random address last sent, last accepted by the chip, accepted when connecting; the peer's
  uint8_t ownType, peerType, preq[7], pres[7], confirm[16];
  bool haveAccepted, haveConfirm;
};
PairCheck *gPair;
void c1(const uint8_t *rand, uint8_t ownType, const uint8_t *own, uint8_t peerType, const uint8_t *peer, uint8_t *out)
{
  static const uint8_t zero[16] = {};
  uint8_t p1[16], p2[16] = {}, in[16], mid[16];
  p1[0] = ownType; p1[1] = peerType;
  memcpy(p1 + 2, gPair->preq, 7); memcpy(p1 + 9, gPair->pres, 7);
  memcpy(p2, peer, 6); memcpy(p2 + 6, own, 6);
  aes_encrypt_ctx ctx;
  aes_encrypt_key128(zero, &ctx);
  for (unsigned i = 0; i < 16; ++i) in[15 - i] = rand[i] ^ p1[i];
  aes_encrypt_cbc(in, zero, 1, mid, &ctx);
  for (unsigned i = 0; i < 16; ++i) in[i] = mid[i] ^ p2[15 - i];
  aes_encrypt_cbc(in, zero, 1, mid, &ctx);
  for (unsigned i = 0; i < 16; ++i) out[i] = mid[15 - i];
}
void pairCheck(const uint8_t *rand)
{
  uint8_t pub[6], v[16];
  for (unsigned i = 0; i < 6; ++i) pub[i] = gT.mac[5 - i];
  const struct { const char *name; const uint8_t *a; } own[] = {{"the one on air", gPair->onAir}, {"the last accepted", gPair->accepted},
    {"the last asked for", gPair->asked}, {"the public one", pub}};
  unsigned hits = 0;
  for (unsigned o = 0; o < 4; ++o) for (unsigned ot = 0; ot < 2; ++ot) for (unsigned pt = 0; pt < 2; ++pt) {
    c1(rand, (uint8_t) ot, own[o].a, (uint8_t) pt, gPair->peer, v);
    if (memcmp(v, gPair->confirm, 16)) continue;
    ++hits;
    IOLog("s9bt: pairing: iOS's confirm value fits own address %s, type %u, peer type %u\n", own[o].name, ot, pt);
  }
  IOLog("s9bt: pairing: %u fits; on air: own type %u, peer type %u; random address set %u, asked == accepted %u, accepted == on air %u\n", hits,
    gPair->ownType, gPair->peerType, gPair->haveAccepted, !memcmp(gPair->asked, gPair->accepted, 6), !memcmp(gPair->accepted, gPair->onAir, 6));
}
void pairWatch(bool out, const uint8_t *b, unsigned n)
{
  static const uint8_t none[6] = {};
  PairCheck *p = gPair;
  if (!p || n < 4) return;
  if (out && b[0] == 1) {
    const unsigned op = b[1] | b[2] << 8;
    if (op == 0x2005 && n >= 10) memcpy(p->asked, b + 4, 6);
    if (op == 0x200d && n >= 17) {
      p->ownType = b[16];
      memcpy(p->onAir, p->accepted, 6);
      IOLog("s9bt: connect: policy %u, peer type %u, own type %u, random address set %u\n", b[8], b[9], b[16], p->haveAccepted);
    }
  } else if (!out && b[0] == 4) {
    if (b[1] == 0x0e && n >= 7 && (b[4] | b[5] << 8) == 0x2005) {
      if (!b[6]) {memcpy(p->accepted, p->asked, 6); p->haveAccepted = true;}
      IOLog("s9bt: random address: status %#x\n", b[6]);
    }
    if (b[1] == 0x3e && n >= 15 && (b[3] == 0x01 || b[3] == 0x0a) && !b[4]) {
      p->peerType = b[8];
      memcpy(p->peer, b + 9, 6);
      if (b[3] == 0x0a && n >= 27) IOLog("s9bt: connected: role %u, peer type %u, chip's own private address %s, peer's %s\n", b[7], b[8],
        !memcmp(b + 15, none, 6) ? "none" : !memcmp(b + 15, p->onAir, 6) ? "== on air" : "SET", memcmp(b + 21, none, 6) ? "SET" : "none");
    }
  } else if (b[0] == 2 && n >= 16 && (b[7] | b[8] << 8) == 6) {
    if (b[9] == 1 || b[9] == 2) {
      memcpy(b[9] == 1 ? p->preq : p->pres, b + 9, 7);
      IOLog("s9bt: pairing: %s io %u oob %u auth %#x key size %u keys %#x/%#x\n", b[9] == 1 ? "request" : "response", b[10], b[11], b[12], b[13], b[14], b[15]);
    }
    if (out && b[9] == 3 && n >= 26) {memcpy(p->confirm, b + 10, 16); p->haveConfirm = true;}
    if (out && b[9] == 4 && n >= 26 && p->haveConfirm) {pairCheck(b + 10); p->haveConfirm = false;}
  }
}
void tracePacket(HciTrace &h, const char *way, const uint8_t *b, unsigned n)
{
  if (!h.on || !n || h.lines >= 4000) return;
  pairWatch(&h == &gTxTrace, b, n);
  if (b[0] == 1 && n >= 4) {
    const unsigned op = b[1] | b[2] << 8;
    if (op == 0x200b || op == 0x200c || op == 0x2005) return;
    ++h.lines;
    // Parameters only where they are settings: event masks, data length, PHY
    if ((op == 0x2001 || op == 0x0c01 || op == 0x0c63) && n >= 12)
      IOLog("s9bt: hci %s cmd %04x mask %02x%02x%02x%02x%02x%02x%02x%02x\n", way, op, b[11], b[10], b[9], b[8], b[7], b[6], b[5], b[4]);
    else if (op == 0x2022 && n >= 10) IOLog("s9bt: hci %s cmd %04x octets %u time %u\n", way, op, b[6] | b[7] << 8, b[8] | b[9] << 8);
    else IOLog("s9bt: hci %s cmd %04x\n", way, op);
  } else if (b[0] == 4 && n >= 3) {
    if (b[1] == 0x13) return;
    const uint8_t v3 = n > 3 ? b[3] : 0, v4 = n > 4 ? b[4] : 0, v5 = n > 5 ? b[5] : 0, v6 = n > 6 ? b[6] : 0;
    if (b[1] == 0x3e && (v3 == 0x02 || v3 == 0x0d || v3 == 0x0b)) return;
    const unsigned done = v4 | v5 << 8;
    if (b[1] == 0x0e && (done == 0x200b || done == 0x200c || done == 0x2005)) return;
    ++h.lines;
    if (b[1] == 0x0e) IOLog("s9bt: hci %s complete %04x status %#x\n", way, done, v6);
    else if (b[1] == 0x0f) IOLog("s9bt: hci %s status %04x status %#x\n", way, v5 | v6 << 8, v3);
    else if (b[1] == 0x3e && v3 == 0x07 && n > 13) IOLog("s9bt: hci %s le 07 tx %u/%u rx %u/%u\n", way, b[6] | b[7] << 8, b[8] | b[9] << 8, b[10] | b[11] << 8, b[12] | b[13] << 8);
    else if (b[1] == 0x3e) IOLog("s9bt: hci %s le %02x status %#x\n", way, v3, v3 == 0x05 || v3 == 0x06 ? 0 : v4);
    else if (b[1] == 0x05 || b[1] == 0x08) IOLog("s9bt: hci %s event %02x status %#x then %#x\n", way, b[1], v3, v6);
    else IOLog("s9bt: hci %s event %02x\n", way, b[1]);
  } else if (b[0] == 2 && n >= 10 && ((b[2] >> 4) & 3) != 1) {
    const unsigned cid = b[7] | b[8] << 8;
    if (cid != 4 && cid != 6) return;
    if (cid == 4 && b[9] == 0x1b) return;   // notifications: a moving mouse sends 66 a second
    ++h.lines;
    // SMP: the message, and for Pairing Failed its reason; ATT: the message, and for an error response the request and its code
    if (cid == 6) IOLog("s9bt: hci %s smp %02x%s %02x\n", way, b[9], b[9] == 5 ? " reason" : "", b[9] == 5 && n > 10 ? b[10] : 0);
    else if (b[9] == 1 && n > 13) IOLog("s9bt: hci %s att error to %02x: %02x\n", way, b[10], b[13]);
    else IOLog("s9bt: hci %s att %02x\n", way, b[9]);
  }
}
// The received stream, byte by byte: H4 type, header with its length, then the rest; the first bytes of each packet are kept
void traceRx(uint8_t v)
{
  HciTrace &h = gRxTrace;
  if (!h.on) return;
  if (h.have < sizeof h.b) h.b[h.have] = v;
  ++h.have;
  if (h.have == 1) {
    h.need = v == 4 ? 3 : v == 2 ? 5 : v == 3 ? 4 : 0;
    if (!h.need) h.have = 0;
    return;
  }
  const unsigned head = h.b[0] == 4 ? 3 : h.b[0] == 2 ? 5 : 4;
  if (h.have == head) h.need = head + (h.b[0] == 4 ? h.b[2] : h.b[0] == 2 ? h.b[3] | h.b[4] << 8 : h.b[3]);
  if (h.have >= head && h.have >= h.need) {tracePacket(h, "in", h.b, h.have < sizeof h.b ? h.have : (unsigned) sizeof h.b); h.have = 0;}
}

// Sends n bytes (H4, as bluetoothd framed them), feeding the FIFO as it drains, and waits for the transfer to finish
void uartWrite(const uint8_t *b, unsigned n)
{
  volatile uint32_t *se = gT.se;
  IOLockLock(gT.txLock);
  tracePacket(gTxTrace, "out", b, n);
  wr(se, 0x618, 1);
  wr(se, 0x270, n);
  wr(se, 0x600, 1u << 27);
  unsigned spins = 0;
  for (unsigned i = 0; i < n; ++i) {
    while ((rd(se, 0x800) & 0x0fffffff) >= 28 && spins < 2000000) {IODelay(5); ++spins;}
    wr(se, 0x700, b[i]);
  }
  for (unsigned i = 0; i < 20000 && !(rd(se, 0x610) & 1); ++i) IODelay(10);
  if (!(rd(se, 0x610) & 1)) {
    IOLog("s9bt: transport: tx of %u bytes didn't finish (status %#x tx_fifo %#x); cancelled\n", n, rd(se, 0x40), rd(se, 0x800));
    wr(se, 0x604, 1u << 2);
  }
  wr(se, 0x618, 1);
  gT.txBytes += n;
  IOLockUnlock(gT.txLock);
}

// Moves what SE6 has received into the byte ring; returns how many bytes it moved
unsigned rxPump(void)
{
  volatile uint32_t *se = gT.se;
  unsigned moved = 0;
  IOLockLock(gT.rxLock);
  for (uint32_t c = rd(se, 0x804) & 0x1ffffff; c; --c) {
    const uint8_t b = (uint8_t) rd(se, 0x780);
    traceRx(b);
    const unsigned next = (gT.head + 1) % kRxRing;
    if (next == gT.tail) {++gT.dropped; continue;}
    gT.rx[gT.head] = b;
    gT.head = next;
    ++moved;
  }
  IOLockUnlock(gT.rxLock);
  gT.rxBytes += moved;
  return moved;
}

errno_t nxPreConnect(kern_nexus_provider_t, proc_t p, kern_nexus_t nexus, nexus_port_t port, kern_channel_t, void **ctx)
{
  kern_pbufpool_t tx = nullptr, rx = nullptr;
  const errno_t e = kern_nexus_get_pbufpool(nexus, &tx, &rx);
  gT.rxPool = rx ? rx : tx;
  *ctx = nullptr;
  IOLog("s9bt: transport: channel opening (pid %d port %u; pools %d)\n", proc_pid(p), port, e);
  return 0;
}
errno_t nxConnected(kern_nexus_provider_t, kern_nexus_t, kern_channel_t)
{
  IOLog("s9bt: transport: channel open\n");
  return 0;
}
void nxPreDisconnect(kern_nexus_provider_t, kern_nexus_t, kern_channel_t) {}
void nxDisconnected(kern_nexus_provider_t, kern_nexus_t, kern_channel_t)
{
  IOLog("s9bt: transport: channel closed (%llu bytes out, %llu in, %llu dropped)\n", gT.txBytes, gT.rxBytes, gT.dropped);
}
errno_t nxRingInit(kern_nexus_provider_t, kern_nexus_t, kern_channel_t, kern_channel_ring_t ring, boolean_t tx, void **ctx)
{
  IOLockLock(gT.ringLock);
  if (tx) gT.txRing = ring; else gT.rxRing = ring;
  IOLockUnlock(gT.ringLock);
  *ctx = nullptr;
  return 0;
}
void nxRingFini(kern_nexus_provider_t, kern_nexus_t, kern_channel_ring_t ring)
{
  IOLockLock(gT.ringLock);
  if (ring == gT.txRing) gT.txRing = nullptr;
  if (ring == gT.rxRing) gT.rxRing = nullptr;
  IOLockUnlock(gT.ringLock);
}
errno_t nxSyncTx(kern_nexus_provider_t, kern_nexus_t, kern_channel_ring_t ring, uint32_t)
{
  kern_channel_slot_t last = nullptr, slot = kern_channel_get_next_slot(ring, nullptr, nullptr);
  uint8_t buf[1024];
  while (slot) {
    const kern_packet_t ph = kern_channel_slot_get_packet(ring, slot);
    last = slot;
    slot = kern_channel_get_next_slot(ring, slot, nullptr);
    if (!ph || !gT.ready) continue;
    const kern_buflet_t b = kern_packet_get_next_buflet(ph, nullptr);
    if (!b) continue;
    const uint8_t *data = (const uint8_t *) kern_buflet_get_data_address(b) + kern_buflet_get_data_offset(b);
    uint32_t n = kern_packet_get_data_length(ph);
    if (n > sizeof buf) n = sizeof buf;
    memcpy(buf, data, n);
    if (n) uartWrite(buf, n);
  }
  if (last) {
    kern_channel_advance_slot(ring, last);
    (void) kern_channel_reclaim(ring);
  }
  return 0;
}
errno_t nxSyncRx(kern_nexus_provider_t, kern_nexus_t, kern_channel_ring_t ring, uint32_t)
{
  (void) kern_channel_reclaim(ring);
  if (!gT.rxPool) return 0;
  kern_channel_slot_t last = nullptr, slot = kern_channel_get_next_slot(ring, nullptr, nullptr);
  while (slot) {
    IOLockLock(gT.rxLock);
    const unsigned have = (gT.head + kRxRing - gT.tail) % kRxRing;
    IOLockUnlock(gT.rxLock);
    if (!have) break;
    kern_packet_t ph = 0;
    if (kern_pbufpool_alloc_nosleep(gT.rxPool, 1, &ph) != 0 || !ph) break;
    const kern_buflet_t b = kern_packet_get_next_buflet(ph, nullptr);
    uint8_t *data = b ? (uint8_t *) kern_buflet_get_data_address(b) : nullptr;
    const uint32_t limit = b ? kern_buflet_get_data_limit(b) : 0;
    if (!data || !limit) {kern_pbufpool_free(gT.rxPool, ph); break;}
    unsigned n = 0;
    IOLockLock(gT.rxLock);
    while (n < limit && gT.tail != gT.head) {data[n++] = gT.rx[gT.tail]; gT.tail = (gT.tail + 1) % kRxRing;}
    IOLockUnlock(gT.rxLock);
    kern_buflet_set_data_offset(b, 0);
    kern_buflet_set_data_length(b, n);
    kern_packet_finalize(ph);
    if (kern_channel_slot_attach_packet(ring, slot, ph) != 0) {kern_pbufpool_free(gT.rxPool, ph); break;}
    last = slot;
    slot = kern_channel_get_next_slot(ring, slot, nullptr);
  }
  if (last) kern_channel_advance_slot(ring, last);
  return 0;
}

errno_t channelInstance(void)
{
  if (gT.instance) return 0;
  struct kern_nexus_init init = {};
  init.nxi_version = KERN_NEXUS_CURRENT_VERSION;
  errno_t e = kern_nexus_controller_alloc_provider_instance(gT.ncd, gT.provUuid, nullptr, nullptr, &gT.nxUuid, &init);
  nexus_port_t port = NEXUS_PORT_KERNEL_PIPE_CLIENT;
  const uuid_t none = {};
  const errno_t b = e ? e : kern_nexus_controller_bind_provider_instance(gT.ncd, gT.nxUuid, &port, proc_selfpid(), none, nullptr, 0,
                                                                         NEXUS_BIND_PID);
  IOLog("s9bt: transport: channel instance %d, bound to pid %d: %d\n", e, proc_selfpid(), b);
  if (!e && b) {kern_nexus_controller_free_provider_instance(gT.ncd, gT.nxUuid); e = b;}
  gT.instance = !e;
  return e;
}

errno_t ctlConnect(kern_ctl_ref, struct sockaddr_ctl *, void **unitinfo)
{
  *unitinfo = nullptr;
  // Whoever holds this control gets the radio's HCI stream, so Apple's Bluetooth programs alone. Not CTL_FLAG_PRIVILEGED:
  // bluetoothd runs as mobile.
  char name[17] = {};
  proc_selfname(name, sizeof name);
  if (strcmp(name, "bluetoothd") && strcmp(name, "BlueTool")) {
    IOLog("s9bt: transport: connect from %s (pid %d) refused\n", name, proc_selfpid());
    return EPERM;
  }
  *unitinfo = &gT;
  unsigned waited = 0;
  while (!gT.ready && waited < 600) {IOSleep(50); ++waited;}   // the chip is patched on its own thread (~10 s)
  IOLog("s9bt: transport: connect from pid %d (chip %s after %u ms)\n", proc_selfpid(), gT.ready ? "ready" : "NOT ready", waited * 50);
  return 0;
}
errno_t ctlDisconnect(kern_ctl_ref, u_int32_t, void *unitinfo)
{
  // XNU calls this for a refused connect too: only an accepted one may take the channel down
  if (!unitinfo) return 0;
  if (gT.instance) {
    kern_nexus_controller_free_provider_instance(gT.ncd, gT.nxUuid);
    gT.instance = false;
  }
  IOLog("s9bt: transport: disconnect\n");
  return 0;
}
errno_t ctlSend(kern_ctl_ref, u_int32_t, void *, mbuf_t m, int)
{
  static int logged;
  if (!logged++) IOLog("s9bt: transport: data on the control socket (unexpected), %zu bytes; dropped\n", mbuf_pkthdr_len(m));
  mbuf_freem(m);
  return 0;
}
errno_t ctlSetopt(kern_ctl_ref, u_int32_t, void *, int opt, void *data, size_t len)
{
  const uint32_t o = (uint32_t) opt;
  if (o == 0x800c5414 && len >= 12) {   // IOAOSSKYSETCHANNELSPEC
    const uint32_t *v = (const uint32_t *) data;
    IOLog("s9bt: transport: channel spec %u %u %u\n", v[0], v[1], v[2]);
    return channelInstance();
  }
  if (o == 0x80487414 && len >= 72) {   // TIOCSETA (_IOW('t', 20, struct termios)): c_cflag at 16, c_ospeed at 64
    const uint8_t *b = (const uint8_t *) data;
    uint64_t cflag = 0, ospeed = 0;
    memcpy(&cflag, b + 16, 8);
    memcpy(&ospeed, b + 64, 8);
    gT.speed = (uint32_t) ospeed;
    IOLog("s9bt: transport: termios set: speed %llu cflag %#llx%s\n", ospeed, cflag,
          ospeed != 115200 ? " (only 115200 is done yet; the UART stays there)" : "");
    return 0;
  }
  IOLog("s9bt: transport: setsockopt %#x (%zu bytes) ignored\n", o, len);
  return 0;
}
errno_t ctlGetopt(kern_ctl_ref, u_int32_t, void *, int opt, void *data, size_t *len)
{
  const uint32_t o = (uint32_t) opt;
  if (o == 0x40105412 && data && *len >= 16) {   // IOAOSSKYGETCHANNELUUID
    const errno_t e = channelInstance();
    if (e) return e;
    memcpy(data, gT.nxUuid, 16);
    *len = 16;
    IOLog("s9bt: transport: channel uuid given\n");
    return 0;
  }
  if (o == 0x40487413 && data && *len >= 72) {   // TIOCGETA
    uint8_t *b = (uint8_t *) data;
    memset(b, 0, 72);
    const uint64_t speed = gT.speed ? gT.speed : 115200, cflag = 0x4b00 | 0x30000;   // CS8 CREAD CLOCAL, CRTS_IFLOW|CCTS_OFLOW
    memcpy(b + 16, &cflag, 8);
    memcpy(b + 56, &speed, 8);
    memcpy(b + 64, &speed, 8);
    *len = 72;
    return 0;
  }
  IOLog("s9bt: transport: getsockopt %#x (%zu bytes) not known\n", o, len ? *len : 0);
  return ENOTSUP;
}

// The nexus provider, the control and the "bluetooth" service, before bluetoothd starts (the chip comes up later)
void transportRegister(void)
{
  gT.txLock = IOLockAlloc();
  gT.rxLock = IOLockAlloc();
  gT.ringLock = IOLockAlloc();
  gT.rx = static_cast<uint8_t *>(IOMallocData(kRxRing));
  if (!gT.rx || !gT.txLock || !gT.rxLock || !gT.ringLock) { IOLog("s9bt: transport: no memory\n"); return; }
  transportMac();
  uuid_t dom = {};
  nexus_attr_t nxa = nullptr;
  errno_t e = kern_nexus_controller_create(&gT.ncd);
  if (!e) e = kern_nexus_get_default_domain_provider(NEXUS_TYPE_KERNEL_PIPE, &dom);
  if (!e) e = kern_nexus_attr_create(&nxa);
  if (!e) {
    kern_nexus_attr_set(nxa, NEXUS_ATTR_SLOT_BUF_SIZE, 1024);
    kern_nexus_attr_set(nxa, NEXUS_ATTR_TX_SLOTS, 64);
    kern_nexus_attr_set(nxa, NEXUS_ATTR_RX_SLOTS, 64);
    struct kern_nexus_provider_init init = {};
    init.nxpi_version = KERN_NEXUS_DOMAIN_PROVIDER_CURRENT_VERSION;
    init.nxpi_flags = NXPIF_VIRTUAL_DEVICE;
    init.nxpi_pre_connect = nxPreConnect;
    init.nxpi_connected = nxConnected;
    init.nxpi_pre_disconnect = nxPreDisconnect;
    init.nxpi_disconnected = nxDisconnected;
    init.nxpi_ring_init = nxRingInit;
    init.nxpi_ring_fini = nxRingFini;
    init.nxpi_sync_tx = nxSyncTx;
    init.nxpi_sync_rx = nxSyncRx;
    e = kern_nexus_controller_register_provider(gT.ncd, dom, (const uint8_t *) "com.apple.nexus.s9.bluetooth", &init, sizeof init,
                                                nxa, &gT.provUuid);
    kern_nexus_attr_destroy(nxa);
  }
  struct kern_ctl_reg reg = {};
  strlcpy(reg.ctl_name, "com.apple.uart.sk.bluetooth", sizeof reg.ctl_name);
  reg.ctl_flags = CTL_FLAG_REG_SOCK_STREAM;
  reg.ctl_connect = ctlConnect;
  reg.ctl_disconnect = ctlDisconnect;
  reg.ctl_send = ctlSend;
  reg.ctl_setopt = ctlSetopt;
  reg.ctl_getopt = ctlGetopt;
  const errno_t c = e ? e : ctl_register(&reg, &gT.ctl);

  // The service bluetoothd matches by name, with the properties it reads through the IODeviceTree plane
  IOService *bt = OSTypeAlloc(IOService);
  bool published = false;
  if (bt && bt->init()) {
    const uint32_t encoding = 1, speed = 115200;
    OSData *d1 = OSData::withBytes(&encoding, 4), *d2 = OSData::withBytes(&speed, 4), *d3 = OSData::withBytes(gT.mac, 6);
    bt->setProperty("transport-encoding", d1);
    bt->setProperty("transport-speed", d2);
    bt->setProperty("local-mac-address", d3);
    // MobileGestalt's bluetooth capability (Settings' Bluetooth row), on a virtual platform (vmm-present), is this /chosen property,
    // as Wi-Fi's is mac-address-wifi0 (UniXNU docs/porting/bluetooth.md, docs/devices/evb10.md). MobileGestalt caches the answer on
    // the Data volume at its first boot, so a Data volume that first booted without it keeps answering false until that cache goes.
    IORegistryEntry *chosen = IORegistryEntry::fromPath("/chosen", gIODTPlane);
    if (chosen) {
      chosen->setProperty("mac-address-bluetooth0", d3);
      chosen->release();
    }
    OSSafeReleaseNULL(d1);
    OSSafeReleaseNULL(d2);
    OSSafeReleaseNULL(d3);
    bt->setName("bluetooth");
    IOService *platform = IOService::getPlatform();
    if (platform && bt->attach(platform)) {
      bt->registerService();
      published = true;
    }
  }
  OSSafeReleaseNULL(bt);
  IOLog("s9bt: transport: nexus provider %d, control %d, service %s\n", e, c, published ? "published" : "NOT published");
}

// After the chip is patched: the RX pump, for good
void transportReady(volatile uint32_t *se)
{
  unsigned trace = 1;
  PE_parse_boot_argn("s9bttrace", &trace, sizeof trace);
  gRxTrace.on = gTxTrace.on = trace != 0;
  if (trace) gPair = (PairCheck *) IOMallocZero(sizeof *gPair);
  gT.se = se;
  gT.ready = true;
  IOLog("s9bt: transport: chip ready; polling SE6\n");
  uint64_t quietSince = mach_absolute_time(), second = 0;
  nanoseconds_to_absolutetime(1000000000ull, &second);
  for (;;) {
    if (rxPump()) {
      quietSince = mach_absolute_time();
      IOLockLock(gT.ringLock);
      if (gT.rxRing) kern_channel_notify(gT.rxRing, 0);
      IOLockUnlock(gT.ringLock);
    }
    if (mach_absolute_time() - quietSince < second) IOSleep(1);
    else s9DarkSleep(kDarkPolls, 10, 40);
  }
}
}  // namespace

static void btBody(uint32_t level);
static void btThread(void *, wait_result_t)
{
  uint32_t level = 0;
  PE_parse_boot_argn("s9bt", &level, sizeof level);
  btBody(level);
  thread_terminate(current_thread());
}
extern "C" void s9_bt_probe(void)
{
  uint32_t level = 0;
  if (!PE_parse_boot_argn("s9bt", &level, sizeof level) || !level) return;
  if (level >= 6) transportRegister();
  if (level >= 5) {
    // The patch download takes ~9 s at 115200: its own thread, so the display's late probe goes on
    thread_t thread;
    if (kernel_thread_start(btThread, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
    return;
  }
  btBody(level);
}
static void btBody(uint32_t level)
{

  IOMemoryMap *gccMap = nullptr;
  volatile uint32_t *gcc = mapRange(kGcc, 0x83000, &gccMap);
  if (!gcc) {native_bt_probe[0] = -1; IOLog("s9bt: no GCC map\n"); return;}
  if (level >= 2) {
    const uint32_t want = kVoteMAhb | kVoteSAhb | kVoteSe6;   // as Sdm845TouchProbe.cpp votes wrapper 1 (no core bits)
    gcc[kVote / 4] = gcc[kVote / 4] | want;
    __asm__ volatile("dsb sy" ::: "memory");
    unsigned waited = 0;
    while ((gcc[kCbcrSe6 / 4] & (1u << 31)) && waited < 100) {IODelay(100); ++waited;}
    IOLog("s9bt: voted wrapper 0 and SE6 on; SE6 branch %s after %u us\n", gcc[kCbcrSe6 / 4] & (1u << 31) ? "still off" : "running",
          waited * 100);
  }
  const uint32_t vote = rd(gcc, kVote), cbcr = rd(gcc, kCbcrSe6), cmd = rd(gcc, kRcgSe6), cfg = rd(gcc, kRcgSe6 + 4);
  native_bt_probe[1] = (int32_t) vote;
  native_bt_probe[2] = (int32_t) cbcr;
  native_bt_probe[0] = 1;
  IOLog("s9bt: gcc vote %#x (wrap0 m_ahb %u s_ahb %u core %u core2x %u se6 %u); se6 cbcr %#x (%s) rcg cmd %#x cfg %#x\n", vote,
        !!(vote & kVoteMAhb), !!(vote & kVoteSAhb), !!(vote & kVoteCore), !!(vote & kVoteCore2x), !!(vote & kVoteSe6), cbcr,
        cbcr & (1u << 31) ? "off" : "running", cmd, cfg);
  gccMap->release();

  static const char *const uartPins[4] = {"cts", "rfr", "tx", "rx"};   // qup_uart6_4pin: 45 CTS, 46 RFR, 47 TX, 48 RX
  for (unsigned i = 0; i < 4; ++i) logPin(kTlmmEast, 45 + i, uartPins[i]);
  logPin(kTlmmNorth, 108, "host-wake");
  logPin(kTlmmNorth, 136, "bt-wake");
  native_bt_probe[0] = 2;

  IOMemoryMap *coreMap = nullptr;
  volatile uint32_t *core = mapRange(kSpmiCore, 0x1100, &coreMap);
  const Channel reg = core ? findChannel(core, 0, 0xC0 + 3 - 1) : Channel{nullptr, nullptr, -1};
  if (!reg.regs) {
    IOLog("s9bt: no SPMI channel for PM8998 GPIO 3 (BT_REG_ON)\n");
  } else {
    // pinctrl-spmi-gpio: TYPE 0x04, SUBTYPE 0x05, RT_STS 0x10, MODE_CTL 0x40, DIG_VIN 0x41, DIG_PULL 0x42, DIG_IN 0x43,
    // DIG_OUT_SRC 0x44, DIG_OUT 0x45, EN_CTL 0x46
    const int en = readByte(reg, 0x46), sts = readByte(reg, 0x10);
    native_bt_probe[4] = en;
    native_bt_probe[5] = sts;
    IOLog("s9bt: pm8998 gpio3 (BT_REG_ON) on channel %d: type %#x subtype %#x rt_sts %#x mode %#x vin %#x pull %#x in %#x "
          "out_src %#x out %#x en %#x\n", reg.number, readByte(reg, 0x04), readByte(reg, 0x05), sts, readByte(reg, 0x40),
          readByte(reg, 0x41), readByte(reg, 0x42), readByte(reg, 0x43), readByte(reg, 0x44), readByte(reg, 0x45), en);
    native_bt_probe[0] = 3;
    reg.map->release();
  }
  if (coreMap) coreMap->release();

  if ((vote & (kVoteMAhb | kVoteSAhb)) != (kVoteMAhb | kVoteSAhb)) {
    IOLog("s9bt: wrapper 0's AHB clocks are not voted on; the engine is not read\n");
    return;
  }
  IOMemoryMap *seMap = nullptr;
  volatile uint32_t *se = mapRange(kSe6, 0x4000, &seMap);
  if (!se) {native_bt_probe[0] = -4; IOLog("s9bt: no SE6 map\n"); return;}
  // geni-se.h: FW_REVISION_RO 0x68 (protocol in bits 15:8: 1 SPI, 2 UART, 3 I2C), GENI_STATUS 0x40, SER_M_CLK_CFG 0x48,
  // HW_PARAM_0 0xe24 (TX FIFO depth in bits 21:16, width in 29:24), and the UART's TX/RX transfer and word-length settings
  const uint32_t fw = rd(se, 0x68);
  native_bt_probe[3] = (int32_t) fw;
  native_bt_probe[0] = 4;
  IOLog("s9bt: se6 fw %#x (protocol %u: %s) status %#x m_clk %#x hw_param0 %#x dma_mode %#x tx_cfg %#x rx_cfg %#x tx_word %#x "
        "rx_word %#x stop %#x m_irq %#x s_irq %#x tx_fifo %#x rx_fifo %#x\n", fw, (fw >> 8) & 0xff,
        ((fw >> 8) & 0xff) == 2 ? "uart" : "not uart", rd(se, 0x40), rd(se, 0x48), rd(se, 0xe24), rd(se, 0x258), rd(se, 0x25c),
        rd(se, 0x280), rd(se, 0x268), rd(se, 0x28c), rd(se, 0x26c), rd(se, 0x610), rd(se, 0x640), rd(se, 0x800), rd(se, 0x804));
  if (level == 3) native_bt_probe[6] = seUart(se, true, false);
  if (level >= 4) native_bt_probe[7] = seUart(se, false, true);
  seMap->release();
}

// PM8998 GPIO 18, the supply of the vibration motor's stage (Sdm845Motor.cpp): an output, high or low. 0 done. Its peripheral has an SPMI channel of its own.
extern "C" int s9_pm8998_gpio18(int on)
{
  static RwChannel channel;
  if (!channel.regs) {
    channel = ownChannel(0, 0xC0 + 18 - 1);
    if (!channel.regs) return -1;
    IOLog("s9motor: pm8998 gpio 18: mode %#x vin %#x out_ctl %#x src %#x en %#x\n", spmiRead(channel, 0x40), spmiRead(channel, 0x41), spmiRead(channel, 0x45),
          spmiRead(channel, 0x44), spmiRead(channel, 0x46));
  }
  const uint8_t level = on ? 0x80 : 0;
  if (spmiWrite(channel, 0x44, level) || spmiWrite(channel, 0x40, 0x01) || spmiWrite(channel, 0x46, 0x80)) return -2;
  return spmiRead(channel, 0x44) == level ? 0 : -3;
}
