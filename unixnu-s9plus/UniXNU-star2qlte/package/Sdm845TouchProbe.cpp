// SPDX-License-Identifier: BSD-2-Clause-Patent
// Sdm845TouchProbe: a check of the S9+'s touchscreen from XNU (milestone 4), before a real driver.
//
// The chip is a Samsung S6SY761 at I2C address 0x48 on QUPv3 wrapper 1's serial engine 3 (i2c11,
// 0xa8c000), pins TLMM 31 (SDA) and 32 (SCL), interrupt TLMM 120, level low. Its supplies are the
// S2DOS05's LDO2 (vdd, 1.8 V) and LDO3 (avdd, 3.0 V); the S2DOS05 sits at 0x60 on a bit-banged bus,
// TLMM 127 (SDA) and 128 (SCL). Three things stand between XNU and the chip, all found by the Windows
// session (windows-s9plus/s9touch, uefi-s9plus AcpiTables/Touch.asl):
//   - the serial engine's FIFO interface is disabled (GENI_IF_DISABLE_RO): firmware set it up for
//     GPI DMA only, which is how Linux drives it (GIC 388 for the engine, the GPI's 312 and 314);
//   - UEFI leaves pins 31 and 32 as plain GPIOs, not muxed to the engine (function 1, qup11);
//   - LDO2 and LDO3 are off when UEFI hands off (S2DOS05 EN 0x19), and the bus's pull-ups hang off
//     the chip's 1.8 V, so the bus reads low until they're on.
// So the probe goes in levels, by boot-arg:
//
//   s9touch=1  reads only, writes nothing: GCC's wrapper 1 S3 and AHB branches and the S3 clock's DFS
//              levels, the five pins, the engine (protocol, FIFO interface, mode, clock) if its clocks
//              run, the apps SMMU's groups for the wrapper's streams, and the GIC's view of the
//              engine's and pin 120's interrupts
//   s9touch=2  also reads, on the wire only: the S2DOS05's registers 0x00-0x09 (bit-banged on 127/128),
//              and, if LDO2 and LDO3 are on, the S6SY761's BOOT_STATUS, DEVICE_ID, PANEL_INFO and
//              FIRMWARE_INTEGRITY
//   s9touch=3  also turns LDO2 and LDO3 on if they're off (EN ORed with 0x06, as Linux's regulator
//              driver and s9touch do; only if their voltages already read 1.8 and 3.0 V), and votes
//              wrapper 1's S3 and AHB clocks if they're off; waits 150 ms, reads the chip's first event
//              (boot complete) as well, and puts EN and the votes back after
//
// The S6SY761 reads go through the engine in FIFO mode, polled, when its clocks run and it's I2C
// (Linux's SPI driver falls back to FIFO mode on such an engine, and UniXNU's QcomGeniSpi has
// allow_fifo_disabled for it; Linux's I2C driver never tries). That writes the engine's mode, packing,
// clock and transfer registers and muxes pins 31/32 to it. If the engine isn't usable, or a transfer
// doesn't complete, or s9touchbus=1, they're bit-banged on pins 31/32 instead, as the Windows driver
// does. Every pin is put back as UEFI left it. Nothing is ever written to the S6SY761: no
// TOUCH_FUNCTION, no SENSE_ON.
//
// Offsets: SDM845's mainline DT (geniqup@ac0000, i2c@a8c000, pinctrl@3400000, pdc@b220000), mainline
// gcc-sdm845.c, pinctrl-sdm845.c, qcom-geni-se.c / geni-se.h, i2c-qcom-geni.c and s6sy761.c. The
// S2DOS05 registers and the bit-banged bus follow windows-s9plus/s9touch.
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <string.h>
#include <sys/sysctl.h>
#include "S9Dark.h"

namespace {

constexpr uint64_t kGccBase = 0x00100000, kGccSize = 0x83000;
constexpr uint64_t kTlmmNorth = 0x03900000;  // pinctrl@3400000 + the NORTH tile (0x500000); 0x1000 a pin
constexpr uint64_t kTlmmSize = 0x81000;      // pins 0-128
constexpr uint64_t kWrapperBase = 0x00ac0000;  // geniqup@ac0000 (QUPv3 wrapper 1)
constexpr uint64_t kSeBase = 0x00a8c000, kSeSize = 0x4000;  // i2c@a8c000, serial engine 3
constexpr uint64_t kSmmuBase = 0x15000000;
constexpr uint64_t kGicdBase = 0x17a00000, kGicdSize = 0x10000;

// GCC (gcc-sdm845.c): the APCS vote register and its wrapper 1 bits, the branches, and S3's RCG
constexpr unsigned kVote = 0x5200c;
constexpr uint32_t kVoteS3 = 1U << 25, kVoteMAhb = 1U << 20, kVoteSAhb = 1U << 21;
constexpr uint32_t kVoteBits = kVoteS3 | kVoteMAhb | kVoteSAhb;
constexpr unsigned kCbcrS3 = 0x183a4, kCbcrMAhb = 0x1800c, kCbcrSAhb = 0x18010;  // S AHB has hardware gating
constexpr unsigned kRcgS3 = 0x183a8;         // CMD +0, CFG +4, DFSR +0x14, levels' CFG/M/N +0x1c/0x5c/0x9c
constexpr unsigned kDfsLevels = 8;

// Pins
enum : unsigned { kTouchSda = 31, kTouchScl = 32, kTouchIrq = 120, kPmicSda = 127, kPmicScl = 128 };
constexpr uint32_t kCfgPull = 3, kCfgPullUp = 3, kCfgFunc = 0xfU << 2, kCfgDrive = 7U << 6, kCfgOe = 1U << 9;
constexpr uint32_t kIoIn = 1, kIoOut = 2;
constexpr uint32_t kCfgQup11 = 1U << 2;      // qup-i2c11-default-state: function qup11 (slot 1), 2 mA, no pull

// Interrupts: the engine's (i2c@a8c000, SPI 356), TLMM's summary (SPI 208), and pin 120 through the
// PDC (its pin 95; qcom,pdc-ranges <94 609 15>: SPI 610)
constexpr unsigned kIntidSe = 32 + 356, kIntidTlmm = 32 + 208, kIntidPin120 = 32 + 610;

// Apps SMMU streams: the wrapper's (SE DMA, geniqup@ac0000 iommus) and wrapper 1's GPI (dma-controller@a00000)
constexpr uint32_t kStreamSeDma = 0x6c3, kStreamGpi = 0x6d6;

// GENI serial engine (geni-se.h, i2c-qcom-geni.c)
enum : unsigned {
  FORCE_DEFAULT = 0x20, OUTPUT_CTRL = 0x24, CGC_CTRL = 0x28, GENI_STATUS = 0x40, SER_M_CLK_CFG = 0x48,
  IF_DISABLE_RO = 0x64, FW_REVISION_RO = 0x68, CLK_SEL = 0x7c, BYTE_GRAN = 0x254, DMA_MODE_EN = 0x258,
  TX_PACKING_CFG0 = 0x260, TX_PACKING_CFG1 = 0x264, I2C_TX_TRANS_LEN = 0x26c, I2C_RX_TRANS_LEN = 0x270,
  I2C_SCL_COUNTERS = 0x278, RX_PACKING_CFG0 = 0x284, RX_PACKING_CFG1 = 0x288,
  M_CMD0 = 0x600, M_CMD_CTRL = 0x604, M_IRQ_STATUS = 0x610, M_IRQ_EN = 0x614, M_IRQ_CLEAR = 0x618,
  S_IRQ_CLEAR = 0x648, TX_FIFOn = 0x700, RX_FIFOn = 0x780, TX_FIFO_STATUS = 0x800, RX_FIFO_STATUS = 0x804,
  TX_WATERMARK = 0x80c, RX_WATERMARK = 0x810, RX_RFR_WATERMARK = 0x814, M_GP_LENGTH = 0x910,
  DMA_TX_IRQ_CLR = 0xc44, DMA_RX_IRQ_CLR = 0xd44, GSI_EVENT_EN = 0xe18, SE_IRQ_EN = 0xe1c,
  HW_PARAM_0 = 0xe24, HW_PARAM_1 = 0xe28, DMA_GENERAL_CFG = 0xe30,
};
constexpr unsigned kProtoI2c = 3;
constexpr uint32_t kCmdDone = 1U << 0, kCmdOverrun = 1U << 1, kIllegalCmd = 1U << 2, kCmdFailure = 1U << 3;
constexpr uint32_t kCmdCancel = 1U << 4, kCmdAbort = 1U << 5, kGpIrq1 = 1U << 10, kGpIrq3 = 1U << 12;
constexpr uint32_t kGpIrq4 = 1U << 13, kRxWatermark = 1U << 26, kRxLast = 1U << 27, kTxWatermark = 1U << 30;
constexpr uint32_t kErrors = kCmdOverrun | kIllegalCmd | kCmdFailure | kGpIrq1 | kGpIrq3 | kGpIrq4;
// geni_se_init's M_COMMON_GENI_M_IRQ_EN, plus select_fifo_mode's done and FIFO bits
constexpr uint32_t kMIrqEn = 0x7eU | (1U << 22) | (1U << 23) | (1U << 24) | (1U << 25) | (1U << 28) | (1U << 29) |
                             kCmdDone | kTxWatermark | kRxWatermark | kRxLast;
constexpr uint32_t kI2cWrite = 1, kI2cRead = 2, kStopStretch = 1U << 2;  // M_CMD opcodes and params
// I2C at 400 kHz (the DT's clock-frequency) from 19.2 MHz: divider 2, high 5, low 11, cycle 22
constexpr uint32_t kSclDivider = 2, kSclCounters = (5U << 20) | (11U << 10) | 22;

// The devices
constexpr uint8_t kTouch = 0x48, kPmic = 0x60;
constexpr uint8_t kPmicEn = 0x03, kPmicLdo2 = 0x05, kPmicLdo3 = 0x06, kEnTouch = 0x06;  // EN bits 1, 2
constexpr uint8_t kVsel1v8 = 0x0c, kVsel3v0 = 0x0c;  // LDO2 1.5 V + 12 x 25 mV, LDO3 2.7 V + 12 x 25 mV
enum : uint8_t {
  S6_FIRMWARE_INTEGRITY = 0x21, S6_PANEL_INFO = 0x23, S6_DEVICE_ID = 0x52, S6_BOOT_STATUS = 0x55,
  S6_READ_ONE_EVENT = 0x60,
};
constexpr uint8_t kBsApplication = 0x20, kFwOk = 0x80;
constexpr uint32_t kHalfUs = 5, kStretchUs = 20000;  // about 100 kHz bit-banged; the chip stretches some reads

struct Probe {
  IOMemoryMap *gccMap = nullptr, *tlmmMap = nullptr, *wrapperMap = nullptr, *seMap = nullptr;
  uintptr_t gcc = 0, tlmm = 0, wrapper = 0, se = 0;
  uint32_t saveCfg[129] = {}, saveIo[129] = {};      // by pin; only the five are used
  bool saved[129] = {};
  bool clocks = false;                                 // S3 and both AHB branches run
  bool geni = false;                                   // the engine is set up for FIFO transfers
  unsigned txDepth = 0, clkLevel = 0;
  int sda = 0, scl = 0;                                // the bit-banged bus
  bool stuck = false;
  uint32_t lastStatus = 0;                             // the engine's M_IRQ status at the end of a transfer
};

Probe gProbe;

uint32_t rd (uintptr_t base, unsigned offset)
{
  return *reinterpret_cast<volatile uint32_t *> (base + offset);
}

void wr (uintptr_t base, unsigned offset, uint32_t value)
{
  __asm__ volatile ("dsb sy" ::: "memory");
  *reinterpret_cast<volatile uint32_t *> (base + offset) = value;
  __asm__ volatile ("dsb sy" ::: "memory");
}

uintptr_t mapPhys (uint64_t phys, uint64_t length, IOMemoryMap **keep)
{
  IODeviceMemory *memory = IODeviceMemory::withRange (phys, length);
  if (!memory) return 0;
  *keep = memory->map (kIOMapInhibitCache);
  memory->release ();
  return *keep ? (*keep)->getVirtualAddress () : 0;
}

// Short waits spin on the counter: IODelay sleeps on a timer whenever interrupts are on (ArmCpu leaves
// cpu_idle_latency unset), far too coarse for a bit-banged half period
void spinUs (uint32_t us)
{
  uint64_t deadline;
  clock_interval_to_deadline (us, kMicrosecondScale, &deadline);
  while (mach_absolute_time () < deadline) {}
}

// ---- pins ----

uint32_t pinCfg (unsigned pin) { return rd (gProbe.tlmm, 0x1000 * pin); }
uint32_t pinIo (unsigned pin) { return rd (gProbe.tlmm, 0x1000 * pin + 4); }

void pinSave (unsigned pin)
{
  if (gProbe.saved[pin]) return;
  gProbe.saveCfg[pin] = pinCfg (pin);
  gProbe.saveIo[pin] = pinIo (pin);
  gProbe.saved[pin] = true;
}

void pinRestore (unsigned pin)
{
  if (!gProbe.saved[pin]) return;
  wr (gProbe.tlmm, 0x1000 * pin + 4, gProbe.saveIo[pin] & kIoOut);
  wr (gProbe.tlmm, 0x1000 * pin, gProbe.saveCfg[pin]);
  gProbe.saved[pin] = false;
}

void logPin (const char *what, unsigned pin)
{
  uint32_t cfg = pinCfg (pin), io = pinIo (pin);
  IOLog ("s9touch: pin %u (%s): cfg %x (func %u, pull %u, drive %u mA, oe %u) io %x (in %u) intr cfg %x status %x\n", pin,
         what, cfg, (cfg >> 2) & 15, cfg & 3, 2 * (((cfg >> 6) & 7) + 1), (cfg >> 9) & 1, io, io & kIoIn,
         rd (gProbe.tlmm, 0x1000 * pin + 8), rd (gProbe.tlmm, 0x1000 * pin + 12));
}

// ---- the bit-banged bus: open drain, the output held at 0 and its enable switched, with the pin's pull-up ----

bool pinLevel (int pin) { return pinIo (pin) & kIoIn; }
void low (int pin) { wr (gProbe.tlmm, 0x1000 * pin, pinCfg (pin) | kCfgOe); }
void release (int pin) { wr (gProbe.tlmm, 0x1000 * pin, pinCfg (pin) & ~kCfgOe); }
void half (void) { spinUs (kHalfUs); }

void pinGpio (int pin)
{
  pinSave (pin);
  wr (gProbe.tlmm, 0x1000 * pin + 4, pinIo (pin) & ~kIoOut);
  wr (gProbe.tlmm, 0x1000 * pin, (pinCfg (pin) & ~(kCfgPull | kCfgFunc | kCfgDrive | kCfgOe)) | kCfgPullUp);
}

// SCL up, waiting for a device that stretches the clock; once stuck, the rest of the transfer doesn't wait
void sclHigh (void)
{
  release (gProbe.scl);
  if (pinLevel (gProbe.scl) || gProbe.stuck) return;
  uint64_t deadline;
  clock_interval_to_deadline (kStretchUs, kMicrosecondScale, &deadline);
  while (!pinLevel (gProbe.scl) && mach_absolute_time () < deadline) spinUs (1);
  if (!pinLevel (gProbe.scl)) gProbe.stuck = true;
}

void start (void)
{
  release (gProbe.sda);
  sclHigh ();
  half ();
  low (gProbe.sda);
  half ();
  low (gProbe.scl);
  half ();
}

void stop (void)
{
  low (gProbe.sda);
  half ();
  sclHigh ();
  half ();
  release (gProbe.sda);
  half ();
}

bool put (uint8_t byte)
{
  for (int i = 7; i >= 0; i--) {
    if (byte & (1U << i)) release (gProbe.sda);
    else low (gProbe.sda);
    half ();
    sclHigh ();
    half ();
    low (gProbe.scl);
  }
  release (gProbe.sda);
  half ();
  sclHigh ();
  half ();
  bool ack = !pinLevel (gProbe.sda);
  low (gProbe.scl);
  half ();
  return ack;
}

uint8_t get (bool ack)
{
  uint8_t byte = 0;
  release (gProbe.sda);
  for (int i = 0; i < 8; i++) {
    half ();
    sclHigh ();
    half ();
    byte = uint8_t ((byte << 1) | (pinLevel (gProbe.sda) ? 1 : 0));
    low (gProbe.scl);
  }
  if (ack) low (gProbe.sda);
  half ();
  sclHigh ();
  half ();
  low (gProbe.scl);
  release (gProbe.sda);
  half ();
  return byte;
}

// Pins as GPIOs with their pull-ups; a device holding SDA low mid-byte lets go after up to nine clocks
void bitBus (int sda, int scl)
{
  gProbe.sda = sda;
  gProbe.scl = scl;
  pinGpio (sda);
  pinGpio (scl);
  spinUs (100);
  gProbe.stuck = false;
  for (int i = 0; i < 9 && !pinLevel (sda) && pinLevel (scl); i++) {
    low (scl);
    half ();
    sclHigh ();
    half ();
  }
  start ();
  stop ();
}

// The register number, a repeated start, then len bytes. 0 on success, else the step that failed.
int bitRead (uint8_t address, uint8_t reg, uint8_t *buffer, unsigned length)
{
  gProbe.stuck = false;
  start ();
  if (!put (uint8_t (address << 1)) || !put (reg)) {
    stop ();
    return 1;
  }
  start ();
  if (!put (uint8_t ((address << 1) | 1))) {
    stop ();
    return 2;
  }
  for (unsigned i = 0; i < length; i++) buffer[i] = get (i + 1 < length);
  stop ();
  return gProbe.stuck ? 3 : 0;
}

int bitWrite (uint8_t address, uint8_t reg, uint8_t value)
{
  gProbe.stuck = false;
  start ();
  bool ok = put (uint8_t (address << 1)) && put (reg) && put (value);
  stop ();
  return ok && !gProbe.stuck ? 0 : 1;
}

// ---- GCC ----

// A branch runs if CLK_OFF is clear; one with hardware gating may read off while idle
bool running (uint32_t cbcr, bool gated) { return !(cbcr & (1U << 31)) || (gated && (cbcr & 2)); }

// S3's DFS levels (clk-rcg2's SE_PERF_* registers; gcc_parent_map_0: 0 TCXO, 1 GPLL0 600 MHz, 6 GPLL0 even
// 300 MHz). The I2C counters assume 19.2 MHz, as Linux's do: the first level at that rate.
bool logClocks (const char *when)
{
  uint32_t vote = rd (gProbe.gcc, kVote), s3 = rd (gProbe.gcc, kCbcrS3), m = rd (gProbe.gcc, kCbcrMAhb);
  uint32_t s = rd (gProbe.gcc, kCbcrSAhb), dfsr = rd (gProbe.gcc, kRcgS3 + 0x14);
  IOLog ("s9touch: %s: gcc vote %x (s3 %u m_ahb %u s_ahb %u) cbcr s3 %x m_ahb %x s_ahb %x rcg cmd %x cfg %x dfsr %x\n", when,
         vote, !!(vote & kVoteS3), !!(vote & kVoteMAhb), !!(vote & kVoteSAhb), s3, m, s, rd (gProbe.gcc, kRcgS3),
         rd (gProbe.gcc, kRcgS3 + 4), dfsr);
  gProbe.clkLevel = kDfsLevels;
  for (unsigned l = 0; l < kDfsLevels; l++) {
    uint32_t cfg = rd (gProbe.gcc, kRcgS3 + 0x1c + 4 * l), mm = rd (gProbe.gcc, kRcgS3 + 0x5c + 4 * l) & 0xffff;
    uint32_t nn = rd (gProbe.gcc, kRcgS3 + 0x9c + 4 * l) & 0xffff;
    unsigned source = (cfg >> 8) & 7, mode = (cfg >> 12) & 3, hid = cfg & 0x1f;
    uint64_t rate = source == 0 ? 19200000ULL : source == 1 ? 600000000ULL : source == 6 ? 300000000ULL : 0;
    if (hid) rate = rate * 2 / (hid + 1);
    if (mode && mm) {
      uint32_t n = ((~nn) & 0xffff) + mm;
      rate = n ? rate * mm / n : 0;
    }
    if (rate == 19200000ULL && gProbe.clkLevel == kDfsLevels) gProbe.clkLevel = l;
    IOLog ("s9touch: %s: s3 dfs level %u: cfg %x m %x n %x -> %llu Hz\n", when, l, cfg, mm, nn, rate);
  }
  gProbe.clocks = running (s3, false) && running (m, false) && running (s, true);
  return gProbe.clocks;
}

// ---- reads only: the engine, the SMMU, the GIC ----

void logEngine (void)
{
  uint32_t fw = rd (gProbe.se, FW_REVISION_RO), param0 = rd (gProbe.se, HW_PARAM_0);
  uint32_t version = rd (gProbe.wrapper, 0x4);         // QUPV3_HW_VER
  uint32_t major = version >> 28, minor = (version >> 16) & 0xfff;
  uint32_t mask = ((major == 3 && minor >= 10) || major > 3) ? 0xff0000U : 0x3f0000U;
  gProbe.txDepth = (param0 & mask) >> 16;
  IOLog ("s9touch: engine: qup %x fw %x (protocol %u) if_disable %x status %x hw_param %x %x (tx fifo %u words of %u bits)\n",
         version, fw, (fw >> 8) & 0xff, rd (gProbe.se, IF_DISABLE_RO), rd (gProbe.se, GENI_STATUS), param0,
         rd (gProbe.se, HW_PARAM_1), gProbe.txDepth, (param0 >> 24) & 0x3f);
  IOLog ("s9touch: engine: dma_mode %x gsi_event %x se_irq_en %x m_irq_en %x m_irq %x clk_sel %x m_clk %x scl %x out %x cgc %x\n",
         rd (gProbe.se, DMA_MODE_EN), rd (gProbe.se, GSI_EVENT_EN), rd (gProbe.se, SE_IRQ_EN), rd (gProbe.se, M_IRQ_EN),
         rd (gProbe.se, M_IRQ_STATUS), rd (gProbe.se, CLK_SEL), rd (gProbe.se, SER_M_CLK_CFG), rd (gProbe.se, I2C_SCL_COUNTERS),
         rd (gProbe.se, OUTPUT_CTRL), rd (gProbe.se, CGC_CTRL));
}

bool matches (uint32_t smr, uint32_t stream)
{
  uint32_t id = smr & 0x7fff, mask = (smr >> 16) & 0x7fff;
  return (smr & 0x80000000U) && ((id ^ stream) & ~mask & 0x7fff) == 0;
}

void logSmmu (void)
{
  IOMemoryMap *map = nullptr;
  uintptr_t smmu = mapPhys (kSmmuBase, 0x1000, &map);
  if (!smmu) {
    IOLog ("s9touch: no SMMU mapping\n");
    return;
  }
  unsigned groups = rd (smmu, 0x20) & 0xff, valid = 0;
  for (unsigned i = 0; i < groups; i++) {
    uint32_t smr = rd (smmu, 0x800 + 4 * i);
    if (!(smr & 0x80000000U)) continue;
    valid++;
    if (matches (smr, kStreamSeDma) || matches (smr, kStreamGpi)) {
      IOLog ("s9touch: smmu smr%u %x s2cr %x matches the wrapper's %s stream\n", i, smr, rd (smmu, 0xc00 + 4 * i),
             matches (smr, kStreamSeDma) ? "SE DMA (6c3)" : "GPI (6d6)");
    }
  }
  IOLog ("s9touch: smmu: %u of %u groups valid (streams 6c3 and 6d6 unmatched unless listed)\n", valid, groups);
  map->release ();
}

void logGic (void)
{
  IOMemoryMap *map = nullptr;
  uintptr_t gicd = mapPhys (kGicdBase, kGicdSize, &map);
  if (!gicd) return;
  const unsigned intids[3] = { kIntidSe, kIntidTlmm, kIntidPin120 };
  const char *names[3] = { "engine", "tlmm summary", "pin 120 (pdc)" };
  for (unsigned i = 0; i < 3; i++) {
    unsigned n = intids[i], word = 4 * (n / 32), bit = n % 32;
    IOLog ("s9touch: gic intid %u (%s): enabled %u pending %u active %u\n", n, names[i], (rd (gicd, 0x100 + word) >> bit) & 1,
           (rd (gicd, 0x200 + word) >> bit) & 1, (rd (gicd, 0x300 + word) >> bit) & 1);
  }
  map->release ();
}

// ---- the engine in FIFO mode, polled (geni_se_init, geni_se_select_fifo_mode, geni_se_config_packing and
// qcom_geni_i2c_conf; i2c-qcom-geni.c's FIFO transfer). Interrupt outputs stay off: SE_IRQ_EN is cleared
// at the end, and the status register is raw. ----

bool geniSetup (void)
{
  uintptr_t se = gProbe.se;
  if (gProbe.clkLevel >= kDfsLevels || gProbe.txDepth < 4 || ((rd (se, HW_PARAM_0) >> 24) & 0x3f) != 32) {
    IOLog ("s9touch: geni: no 19.2 MHz level (%u) or an unexpected FIFO (%u words); not used\n", gProbe.clkLevel, gProbe.txDepth);
    return false;
  }
  // geni_se_irq_clear, geni_se_io_init, geni_se_io_set_mode
  wr (se, GSI_EVENT_EN, 0);
  wr (se, M_IRQ_CLEAR, 0xffffffffU);
  wr (se, S_IRQ_CLEAR, 0xffffffffU);
  wr (se, DMA_TX_IRQ_CLR, 0xffffffffU);
  wr (se, DMA_RX_IRQ_CLR, 0xffffffffU);
  wr (se, CGC_CTRL, rd (se, CGC_CTRL) | 0x7f);
  wr (se, DMA_GENERAL_CFG, rd (se, DMA_GENERAL_CFG) | 0xf);
  wr (se, OUTPUT_CTRL, 0x7f);
  wr (se, FORCE_DEFAULT, 1);
  wr (se, DMA_MODE_EN, rd (se, DMA_MODE_EN) & ~1U);
  wr (se, RX_WATERMARK, gProbe.txDepth - 1);
  wr (se, RX_RFR_WATERMARK, gProbe.txDepth);
  wr (se, M_IRQ_EN, rd (se, M_IRQ_EN) | kMIrqEn);
  // 8-bit words, four to a FIFO word, MSB first (geni_se_config_packing (8, 4, true))
  wr (se, TX_PACKING_CFG0, 0x7f8fe);
  wr (se, TX_PACKING_CFG1, 0xffefe);
  wr (se, RX_PACKING_CFG0, 0x7f8fe);
  wr (se, RX_PACKING_CFG1, 0xffefe);
  wr (se, BYTE_GRAN, 0);
  wr (se, CLK_SEL, gProbe.clkLevel);
  wr (se, SER_M_CLK_CFG, (kSclDivider << 4) | 1);
  wr (se, I2C_SCL_COUNTERS, kSclCounters);
  wr (se, SE_IRQ_EN, 0);
  IOLog ("s9touch: geni: fifo mode, level %u, 400 kHz: dma_mode %x m_irq_en %x m_clk %x scl %x status %x\n", gProbe.clkLevel,
         rd (se, DMA_MODE_EN), rd (se, M_IRQ_EN), rd (se, SER_M_CLK_CFG), rd (se, I2C_SCL_COUNTERS), rd (se, GENI_STATUS));
  // The pins to the engine
  pinSave (kTouchSda);
  pinSave (kTouchScl);
  wr (gProbe.tlmm, 0x1000 * kTouchSda, kCfgQup11);
  wr (gProbe.tlmm, 0x1000 * kTouchScl, kCfgQup11);
  return true;
}

// Cancel, then abort, a command that didn't finish
void geniStop (void)
{
  uintptr_t se = gProbe.se;
  wr (se, TX_WATERMARK, 0);
  const uint32_t bits[2] = { kCmdCancel, kCmdAbort };
  for (uint32_t bit : bits) {
    wr (se, M_CMD_CTRL, bit == kCmdCancel ? 1U << 2 : 1U << 1);
    for (unsigned i = 0; i < 1000; i++) {
      uint32_t status = rd (se, M_IRQ_STATUS);
      if (status & (bit | kCmdDone)) {
        wr (se, M_IRQ_CLEAR, status);
        IOLog ("s9touch: geni: %s done (m_irq %x status %x)\n", bit == kCmdCancel ? "cancel" : "abort", status,
               rd (se, GENI_STATUS));
        return;
      }
      spinUs (10);
    }
  }
  IOLog ("s9touch: geni: neither cancel nor abort completed (status %x); the engine is left alone\n", rd (se, GENI_STATUS));
}

// One message: a write of length bytes, or a read into buffer. stretch: a repeated start follows.
// 0 on success; 1 address NACK, 2 data NACK, 3 another error, 4 timeout.
int geniMessage (uint8_t address, uint8_t *buffer, unsigned length, bool read, bool stretch)
{
  uintptr_t se = gProbe.se;
  uint32_t param = (stretch ? kStopStretch : 0) | ((uint32_t (address) << 9) & 0xfe00U);
  unsigned done = 0;
  wr (se, M_IRQ_CLEAR, 0xffffffffU);
  wr (se, read ? I2C_RX_TRANS_LEN : I2C_TX_TRANS_LEN, length);
  wr (se, M_CMD0, ((read ? kI2cRead : kI2cWrite) << 27) | param);
  if (!read) wr (se, TX_WATERMARK, 1);
  uint64_t deadline;
  clock_interval_to_deadline (10000, kMicrosecondScale, &deadline);
  uint32_t seen = 0;
  for (;;) {
    uint32_t status = rd (se, M_IRQ_STATUS);
    if (status) {
      wr (se, M_IRQ_CLEAR, status);
      seen |= status;
      if (read && (status & (kRxWatermark | kRxLast))) {
        uint32_t words = rd (se, RX_FIFO_STATUS) & 0x1ffffff;
        for (uint32_t w = 0; w < words; w++) {
          uint32_t value = rd (se, RX_FIFOn);
          for (unsigned b = 0; b < 4 && done < length; b++, value >>= 8) buffer[done++] = uint8_t (value);
        }
      }
      if (!read && (status & kTxWatermark)) {
        while (done < length) {
          uint32_t value = 0;
          for (unsigned b = 0; b < 4 && done < length; b++) value |= uint32_t (buffer[done++]) << (8 * b);
          wr (se, TX_FIFOn, value);
        }
        wr (se, TX_WATERMARK, 0);
      }
      if (status & kCmdDone) break;
    }
    if (mach_absolute_time () >= deadline) break;
    spinUs (2);
  }
  gProbe.lastStatus = seen;
  if (!(seen & kCmdDone)) {
    IOLog ("s9touch: geni: %s of %u bytes at %x timed out (m_irq %x status %x tx %x rx %x)\n", read ? "read" : "write", length,
           address, seen, rd (se, GENI_STATUS), rd (se, TX_FIFO_STATUS), rd (se, RX_FIFO_STATUS));
    geniStop ();
    return 4;
  }
  if (seen & kErrors) {
    bool nack = seen & kGpIrq1;
    int code = nack ? (rd (se, M_GP_LENGTH) ? 2 : 1) : 3;
    IOLog ("s9touch: geni: %s of %u bytes at %x: m_irq %x (%s)\n", read ? "read" : "write", length, address, seen,
           code == 1 ? "address NACK" : code == 2 ? "data NACK" : (seen & kGpIrq4) ? "arbitration lost" :
           (seen & kGpIrq3) ? "bus protocol" : "command error");
    return code;
  }
  return read && done != length ? 3 : 0;
}

int geniRead (uint8_t address, uint8_t reg, uint8_t *buffer, unsigned length)
{
  int status = geniMessage (address, &reg, 1, false, true);
  return status ? status : geniMessage (address, buffer, length, true, false);
}

// ---- the chips ----

// The bus the S6SY761 reads go through: the engine, or bit-banged when it isn't usable or a transfer fails
int touchRead (uint8_t reg, uint8_t *buffer, unsigned length)
{
  if (gProbe.geni) {
    int status = geniRead (kTouch, reg, buffer, length);
    if (status != 4 && status != 3) return status;
    IOLog ("s9touch: geni transfer failed (%d); bit-banging pins 31/32 from here on\n", status);
    gProbe.geni = false;
    pinRestore (kTouchSda);
    pinRestore (kTouchScl);
    bitBus (kTouchSda, kTouchScl);
  }
  return bitRead (kTouch, reg, buffer, length);
}

void logBytes (const char *what, int status, const uint8_t *bytes, unsigned length)
{
  if (status) {
    IOLog ("s9touch: %s: failed (%d)\n", what, status);
    return;
  }
  char text[3 * 16 + 1];
  unsigned n = 0;
  for (unsigned i = 0; i < length && i < 16; i++) n += snprintf (text + n, sizeof (text) - n, " %02x", bytes[i]);
  text[n] = '\0';
  IOLog ("s9touch: %s:%s\n", what, text);
}

// The S2DOS05's registers 0x00-0x09 into r; at level 3 LDO2 and LDO3 on if they're off. Returns EN as
// found (or -1), and whether this probe turned them on. The PMIC's pins go back as UEFI left them.
int pmic (unsigned stage, bool *turnedOn)
{
  *turnedOn = false;
  bitBus (kPmicSda, kPmicScl);
  uint8_t r[10] = {};
  int status = 0;
  for (uint8_t i = 0; i < 10 && !status; i++) status = bitRead (kPmic, i, &r[i], 1);
  logBytes ("S2DOS05 00-09", status, r, 10);
  uint8_t again = 0;
  if (status || bitRead (kPmic, kPmicEn, &again, 1) || again != r[kPmicEn]) {
    IOLog ("s9touch: S2DOS05: no steady answer; leaving it alone\n");
    pinRestore (kPmicSda);
    pinRestore (kPmicScl);
    return -1;
  }
  uint8_t en = r[kPmicEn];
  IOLog ("s9touch: S2DOS05 EN %02x: LDO2 (vdd 1.8 V) %s, LDO3 (avdd 3.0 V) %s; vsel %02x %02x\n", en, en & 2 ? "on" : "off",
         en & 4 ? "on" : "off", r[kPmicLdo2] & 0x7f, r[kPmicLdo3] & 0x7f);
  if (stage >= 3 && (en & kEnTouch) != kEnTouch) {
    if ((r[kPmicLdo2] & 0x7f) != kVsel1v8 || (r[kPmicLdo3] & 0x7f) != kVsel3v0) {
      IOLog ("s9touch: S2DOS05: LDO2/LDO3 not set to 1.8/3.0 V; not turning them on\n");
    } else if (bitWrite (kPmic, kPmicEn, uint8_t (en | kEnTouch))) {
      IOLog ("s9touch: S2DOS05: EN write failed\n");
    } else {
      *turnedOn = true;
      uint8_t now = 0;
      if (!bitRead (kPmic, kPmicEn, &now, 1)) IOLog ("s9touch: S2DOS05 EN now %02x\n", now);
    }
  }
  pinRestore (kPmicSda);
  pinRestore (kPmicScl);
  return en;
}

void pmicRestore (uint8_t en)
{
  bitBus (kPmicSda, kPmicScl);
  uint8_t now = 0;
  int status = bitWrite (kPmic, kPmicEn, en);
  if (!status) status = bitRead (kPmic, kPmicEn, &now, 1);
  IOLog ("s9touch: S2DOS05 EN back to %02x: %s (reads %02x)\n", en, status ? "failed" : "ok", now);
  pinRestore (kPmicSda);
  pinRestore (kPmicScl);
}

// The S6SY761's read-only registers (s6sy761_power_on and s6sy761_hw_init, without the writes)
void touch (bool fresh)
{
  uint8_t b[11] = {};
  int status;
  if (fresh) {
    IOLog ("s9touch: pin 120 before the first event: %u\n", pinLevel (kTouchIrq));
    status = touchRead (S6_READ_ONE_EVENT, b, 8);
    logBytes ("first event (60)", status, b, 8);
    if (!status) {
      unsigned event = (b[0] >> 2) & 0xf;
      IOLog ("s9touch: first event: %s (type %u, info %x), pin 120 now %u\n",
             (event == 2 || event == 7) && b[1] == 0 ? "boot complete" : "not boot complete", event, b[1], pinLevel (kTouchIrq));
    }
  }
  uint8_t boot = 0;
  for (unsigned attempt = 0; attempt < 20; attempt++) {
    status = touchRead (S6_BOOT_STATUS, &boot, 1);
    if (!status && boot == kBsApplication) break;
    IOSleep (50);
  }
  IOLog ("s9touch: BOOT_STATUS (55): %s %02x (%s)\n", status ? "failed" : "", boot,
         boot == kBsApplication ? "application" : boot == 0x10 ? "boot loader" : "unexpected");
  if (status) return;
  status = touchRead (S6_DEVICE_ID, b, 3);
  logBytes ("DEVICE_ID (52)", status, b, 3);
  if (!status) IOLog ("s9touch: device id %04x\n", (uint32_t (b[1]) << 8) | b[2]);
  status = touchRead (S6_PANEL_INFO, b, 11);
  logBytes ("PANEL_INFO (23)", status, b, 11);
  if (!status) {
    IOLog ("s9touch: panel %u x %u, %u tx channels\n", (uint32_t (b[0]) << 8) | b[1], (uint32_t (b[2]) << 8) | b[3], b[8]);
  }
  status = touchRead (S6_FIRMWARE_INTEGRITY, b, 1);
  if (!status) IOLog ("s9touch: FIRMWARE_INTEGRITY (21): %02x (%s)\n", b[0], b[0] == kFwOk ? "ok" : "not ok");
  else IOLog ("s9touch: FIRMWARE_INTEGRITY (21): failed (%d)\n", status);
  IOLog ("s9touch: done, through %s; pin 120 %u\n", gProbe.geni ? "the GENI engine (FIFO mode)" : "bit-banged pins 31/32",
         pinLevel (kTouchIrq));
}

void run (unsigned stage)
{
  gProbe.gcc = mapPhys (kGccBase, kGccSize, &gProbe.gccMap);
  gProbe.tlmm = mapPhys (kTlmmNorth, kTlmmSize, &gProbe.tlmmMap);
  gProbe.wrapper = mapPhys (kWrapperBase, 0x1000, &gProbe.wrapperMap);
  gProbe.se = mapPhys (kSeBase, kSeSize, &gProbe.seMap);
  if (!gProbe.gcc || !gProbe.tlmm || !gProbe.wrapper || !gProbe.se) {
    IOLog ("s9touch: mapping failed\n");
    return;
  }
  logPin ("touch SDA", kTouchSda);
  logPin ("touch SCL", kTouchScl);
  logPin ("touch interrupt", kTouchIrq);
  logPin ("S2DOS05 SDA", kPmicSda);
  logPin ("S2DOS05 SCL", kPmicScl);
  logGic ();
  logSmmu ();
  bool clocks = logClocks ("as UEFI left them");
  // An engine whose clocks are off can stall the read that touches it; say so first
  if (clocks) {
    IOLog ("s9touch: reading the engine next\n");
    logEngine ();
  } else {
    IOLog ("s9touch: the engine's clocks are off: not reading it\n");
  }
  if (stage < 2) {
    IOLog ("s9touch: level 1 done (s9touch=2 reads the S2DOS05 and the chip, s9touch=3 powers it)\n");
    return;
  }

  bool turnedOn = false;
  int en = pmic (stage, &turnedOn);
  bool powered = en >= 0 && ((en & kEnTouch) == kEnTouch || turnedOn);
  if (!powered) {
    IOLog ("s9touch: touch supplies off: no touch reads (s9touch=3 turns them on)\n");
    return;
  }
  if (turnedOn) IOSleep (150);                       // Linux waits 140 ms

  uint32_t vote = rd (gProbe.gcc, kVote);
  bool voted = false;
  if (stage >= 3 && !clocks) {
    wr (gProbe.gcc, kVote, vote | kVoteBits);
    voted = true;
    for (unsigned i = 0; i < 200 && !clocks; i++) {
      spinUs (10);
      clocks = running (rd (gProbe.gcc, kCbcrS3), false) && running (rd (gProbe.gcc, kCbcrMAhb), false) &&
               running (rd (gProbe.gcc, kCbcrSAhb), true);
    }
    clocks = logClocks ("voted");
    if (clocks) {
      IOLog ("s9touch: reading the engine next\n");
      logEngine ();
    }
  }
  int forceGpio = 0;
  PE_parse_boot_argn ("s9touchbus", &forceGpio, sizeof (forceGpio));
  uint32_t fw = clocks ? rd (gProbe.se, FW_REVISION_RO) : 0;
  if (forceGpio == 1) {
    IOLog ("s9touch: s9touchbus=1: bit-banged\n");
  } else if (!clocks || ((fw >> 8) & 0xff) != kProtoI2c) {
    IOLog ("s9touch: engine %s: bit-banged\n", clocks ? "not I2C" : "not clocked");
  } else {
    gProbe.geni = geniSetup ();
  }
  if (!gProbe.geni) bitBus (kTouchSda, kTouchScl);
  IOLog ("s9touch: touch bus idle: SDA %u SCL %u interrupt %u\n", pinLevel (kTouchSda), pinLevel (kTouchScl), pinLevel (kTouchIrq));
  touch (turnedOn || stage >= 3);

  pinRestore (kTouchSda);
  pinRestore (kTouchScl);
  if (voted) wr (gProbe.gcc, kVote, vote);
  if (turnedOn) pmicRestore (uint8_t (en));
}

// ---- level 4: the driver (s9touch=4, with sheng-touch-hid=1) ----
//
// s6sy761.c's power on and interrupt handler, polled: the supplies stay on, the chip gets TOUCH_FUNCTION (touch
// reporting) and SENSE_ON, and a thread reads its events while pin 120 is low (level low, as the DT has it) over the
// bit-banged pins 31/32. Each frame goes to HidInputProbe.cpp's touch globals under their seqlock (odd while
// written), then to the sink NativeHidInput registered. Coordinates: the chip's 0..4095 (PANEL_INFO 0x1000 x 0x1000)
// scaled to the axis maxima NativeHidInput maps to 0..32767 (30480 and 20320).
extern "C" {
volatile uint32_t native_s9_touch_reports;
extern volatile uint32_t native_touch_edge_stats[4];   // NativeHidInput.cpp
extern volatile uint32_t native_touch_seq, native_touch_count;
extern volatile int native_touch_xs[12], native_touch_ys[12], native_touch_ids[12];
extern void (*volatile native_touch_sink)(void *);
extern void *volatile native_touch_sink_context;
extern volatile uint32_t native_ufs_dpu_band[3];   // Sdm845UfsProbe.cpp: the letterbox's first panel row, its rows, the panel's rows
}
// Samsung's sec_ts (the S9's stock driver) adds TS_STATUS (system mode, state, ...), STATEMANAGE_ON and CHG_SYSMODE
enum : uint8_t { S6_TOUCH_FUNCTION = 0x30, S6_SENSE_ON = 0x10, S6_READ_ALL_EVENT = 0x61, S6_TS_STATUS = 0xaf,
                 S6_STATEMANAGE_ON = 0x8e, S6_CHG_SYSMODE = 0xd7, S6_SENSE_OFF = 0x11, S6_CLEAR_EVENT_STACK = 0x62,
                 S6_MUTU_RAW_TYPE = 0x70, S6_READ_RAWDATA = 0x72 };
constexpr unsigned kFingers = 10, kAxis = 4096;

struct Finger { bool down; int x, y; };
Finger gFingers[kFingers];
uint32_t gTouchEvents, gTouchFrames, gTouchErrors, gTouchLogged;
// Contacts the chip called a palm (touch type 5, with TOUCH_FUNCTION's bit 5): kept from iOS until they lift. iOS has no palm type, and a hand
// around the edge as extra fingers turns a tap into a multi-finger touch (uw19: up to four fingers, three lifting together at x 4063-4095).
bool gPalm[kFingers];
uint32_t gPalms, gChipResets;
uint32_t gTouchFunc = 0x61;

// Bytes after the register, with no read: SMBus write word (low byte first) or, with length 0, a bare command
int bitCommand (uint8_t address, uint8_t reg, const uint8_t *bytes, unsigned length)
{
  gProbe.stuck = false;
  start ();
  bool ok = put (uint8_t (address << 1)) && put (reg);
  for (unsigned i = 0; ok && i < length; i++) ok = put (bytes[i]);
  stop ();
  return ok && !gProbe.stuck ? 0 : 1;
}

// The chip's y (0..4095 down the whole panel) as the digitizer's 0..20320 down the display iOS has. Letterboxed
// (native_ufs_dpu_band), the picture takes only some panel rows: a touch maps into them, and one on the black above or below
// counts as the picture's edge, so a swipe that starts there (the dock, the status bar) still starts at the edge.
int touchY (int y)
{
  const int top = int (native_ufs_dpu_band[0]), rows = int (native_ufs_dpu_band[1]), panel = int (native_ufs_dpu_band[2]);
  if (!rows || !panel) return y * 20320 / int (kAxis);
  const int row = y * panel / int (kAxis) - top;
  return row <= 0 ? 0 : row >= rows ? 20320 : row * 20320 / rows;
}

void touchPublish (void)
{
  native_s9_touch_reports = native_s9_touch_reports + 1;   // Sdm845Thermal's touch boost
  native_touch_seq = native_touch_seq + 1;   // odd: being written
  __asm__ volatile ("dmb ish" ::: "memory");
  unsigned n = 0;
  for (unsigned i = 0; i < kFingers; i++) {
    if (!gFingers[i].down) continue;
    native_touch_ids[n] = int (i);
    native_touch_xs[n] = gFingers[i].x * 30480 / int (kAxis);
    native_touch_ys[n] = touchY (gFingers[i].y);
    n++;
  }
  native_touch_count = n;
  __asm__ volatile ("dmb ish" ::: "memory");
  native_touch_seq = native_touch_seq + 1;   // even: whole
  gTouchFrames++;
  if (void (*sink) (void *) = native_touch_sink) sink (native_touch_sink_context);
}

// Milliseconds since boot, for the timed lines
uint64_t nowMs (void)
{
  uint64_t ns = 0;
  absolutetime_to_nanoseconds (mach_absolute_time (), &ns);
  return ns / 1000000;
}

// The read loop's counters for the 10 s reports (touch4: 2 minutes of touches gave no events at all, then 306 in 20 s, and
// these tell a quiet chip from a pin that reads high while events wait): passes, polls with pin 120 low, reads with no
// event, events found by the pin-blind read (s9touchpoll), and the longest gap between passes
uint32_t gPasses, gPinLow, gEmpty, gBlindEvents, gBlindReads, gMaxGapMs, gTimedLogged, gOtherLogged;
uint64_t gLastEventMs;                        // the last coordinate event, for s9touchrearm
uint8_t gTx, gRx;                             // PANEL_INFO's channel counts, for the delta frame
uint8_t gRaw[2048];

// sec_ts_read_frame after sec_ts_fix_tmode (with fix): the frame type into MUTU_RAW_TYPE, 50 ms, then tx x rx big-endian int16
// from READ_RAWDATA, and the type back to 0xff. -1 if the type couldn't be set, else bitRead's status. (Like touch7-9, the touch
// mode stays fixed afterwards: sec_ts_release_tmode isn't sent.)
int touchFrame (uint8_t type, uint8_t *out, unsigned bytes, bool fix, uint64_t *took)
{
  const uint8_t off = 0, mode[2] = { 2, 2 }, none = 0xff;
  if (fix) {
    bitCommand (kTouch, S6_STATEMANAGE_ON, &off, 1);
    IOSleep (20);
    bitCommand (kTouch, S6_CHG_SYSMODE, mode, 2);
    IOSleep (20);
  }
  if (bitCommand (kTouch, S6_MUTU_RAW_TYPE, &type, 1)) return -1;
  IOSleep (50);
  const uint64_t start = nowMs ();
  const int status = bitRead (kTouch, S6_READ_RAWDATA, out, bytes);
  *took = nowMs () - start;
  bitCommand (kTouch, S6_MUTU_RAW_TYPE, &none, 1);
  return status;
}

inline int node (const uint8_t *frame, unsigned i) { return int16_t ((frame[2 * i] << 8) | frame[2 * i + 1]); }

// sec_ts_read_frame (TYPE_RAW_DATA, "Total - Offset: delta data") after sec_ts_fix_tmode: one frame of big-endian int16 per
// node, logged as its extremes and the nodes at half the maximum or more. A finger the chip still sees shows as a peak.
void touchDelta (const char *why)
{
  const unsigned bytes = unsigned (gTx) * gRx * 2;
  if (!bytes || bytes > sizeof (gRaw)) return;
  uint64_t took = 0;
  const int status = touchFrame (0, gRaw, bytes, true, &took);
  if (status) {
    IOLog ("s9touch: delta (%s): %s (%d)\n", why, status < 0 ? "setting the type failed" : "read failed", status);
    return;
  }
  int max = -32768, min = 32767;
  unsigned at = 0, count = 0;
  long total = 0;
  for (unsigned i = 0; i < bytes / 2; i++) {
    const int v = node (gRaw, i);
    total += v < 0 ? -v : v;
    if (v > max) { max = v; at = i; }
    if (v < min) min = v;
  }
  for (unsigned i = 0; max > 0 && i < bytes / 2; i++)
    if (node (gRaw, i) * 2 >= max) count++;
  IOLog ("s9touch: %llu ms: delta (%s): max %d at tx %u rx %u, min %d, %u nodes >= max/2, mean |d| %ld (%u x %u, %llu ms)\n",
         nowMs (), why, max, at / gRx, at % gRx, min, count, total / long (bytes / 2), gTx, gRx, took);
}

// s9touchraw=<ms>: that often (from 30 s into boot, at most 900 times), the raw capacitance frame (type 29, TYPE_OFFSET_DATA_SDC:
// what the stock driver's run_rawcap_read reads; Lineage gave 448-665 with no finger) and the delta frame (type 0) right after it.
// raw1 read type 5, which on this chip tracks the delta (mean about -82) and never showed the finger. The first raw frame,
// taken before anyone touches the phone, is kept as a reference. Each line gives raw against that reference (a finger shows there
// even if the chip's own baseline has absorbed it), raw against the frame before (a chip that isn't scanning repeats its frame
// exactly: "same" reaches the node count) and the delta's peak. touch8/9's dead stretches had flat deltas with a finger down;
// this tells "not scanning" (raw frozen), "baseline absorbed the finger" (raw-ref peaks, delta flat) and "no signal" (both flat).
uint8_t gRawRef[2048], gRawLast[2048], gRawNow[2048];
void touchRaw (unsigned index)
{
  const unsigned nodes = unsigned (gTx) * gRx, bytes = nodes * 2;
  if (!nodes || bytes > sizeof (gRawNow)) return;
  uint64_t tookRaw = 0, tookDelta = 0;
  int status = touchFrame (29, gRawNow, bytes, true, &tookRaw);
  if (status) {
    IOLog ("s9touch: %llu ms: raw %u: %s (%d)\n", nowMs (), index, status < 0 ? "setting the type failed" : "read failed", status);
    return;
  }
  long sum = 0;
  int lo = 32767, hi = -32768;
  for (unsigned i = 0; i < nodes; i++) {
    const int v = node (gRawNow, i);
    sum += v;
    if (v < lo) lo = v;
    if (v > hi) hi = v;
  }
  if (index == 0) {
    memcpy (gRawRef, gRawNow, bytes);
    memcpy (gRawLast, gRawNow, bytes);
    IOLog ("s9touch: %llu ms: raw reference: mean %ld, min %d, max %d (%u x %u, %llu ms)\n", nowMs (), sum / long (nodes), lo, hi,
           gTx, gRx, tookRaw);
    return;
  }
  int up = -32768, down = 32767, jump = 0;
  unsigned upAt = 0, downAt = 0, half = 0, same = 0;
  long refTotal = 0, lastTotal = 0;
  for (unsigned i = 0; i < nodes; i++) {
    const int d = node (gRawNow, i) - node (gRawRef, i), m = node (gRawNow, i) - node (gRawLast, i);
    refTotal += d < 0 ? -d : d;
    lastTotal += m < 0 ? -m : m;
    if (d > up) { up = d; upAt = i; }
    if (d < down) { down = d; downAt = i; }
    if ((m < 0 ? -m : m) > jump) jump = m < 0 ? -m : m;
    if (!m) same++;
  }
  // nodes at half the larger excursion from the reference, either way
  const int peak = up > -down ? up : -down;
  for (unsigned i = 0; peak > 0 && i < nodes; i++) {
    const int d = node (gRawNow, i) - node (gRawRef, i);
    if ((d < 0 ? -d : d) * 2 >= peak) half++;
  }
  memcpy (gRawLast, gRawNow, bytes);
  int dmax = -32768;
  unsigned dAt = 0, dHalf = 0;
  status = touchFrame (0, gRaw, bytes, false, &tookDelta);
  if (!status) {
    for (unsigned i = 0; i < nodes; i++)
      if (node (gRaw, i) > dmax) { dmax = node (gRaw, i); dAt = i; }
    for (unsigned i = 0; dmax > 0 && i < nodes; i++)
      if (node (gRaw, i) * 2 >= dmax) dHalf++;
  }
  IOLog ("s9touch: %llu ms: raw %u: mean %ld; vs ref +%d at %u,%u, %d at %u,%u, %u nodes >= peak/2, mean |d| %ld; vs last "
         "mean |d| %ld, max %d, %u of %u same; delta %s%d at %u,%u, %u >= max/2 (%llu+%llu ms)\n", nowMs (), index,
         sum / long (nodes), up, upAt / gRx, upAt % gRx, down, downAt / gRx, downAt % gRx, half, refTotal / long (nodes),
         lastTotal / long (nodes), jump, same, nodes, status ? "failed " : "", status ? status : dmax, dAt / gRx, dAt % gRx, dHalf,
         tookRaw, tookDelta);
}

// TOUCH_FUNCTION and SENSE_ON; 0 if both went out
int touchStart (void)
{
  const uint8_t function[2] = { uint8_t (gTouchFunc), uint8_t (gTouchFunc >> 8) };
  const int status = bitCommand (kTouch, S6_TOUCH_FUNCTION, function, 2);
  return bitCommand (kTouch, S6_SENSE_ON, nullptr, 0) | status << 1;
}

// All fingers up; true if any was down
bool touchLiftAll (void)
{
  bool any = false;
  for (unsigned i = 0; i < kFingers; i++) {
    any |= gFingers[i].down;
    gFingers[i].down = false;
    gPalm[i] = false;
  }
  return any;
}

// s9touchrearm: SENSE_OFF, CLEAR_EVENT_STACK, SENSE_ON (s6sy761's close and open), with any finger still down released first
void touchRearm (void)
{
  const bool any = touchLiftAll ();
  if (any) touchPublish ();
  const int off = bitCommand (kTouch, S6_SENSE_OFF, nullptr, 0);
  IOSleep (20);
  const int clear = bitCommand (kTouch, S6_CLEAR_EVENT_STACK, nullptr, 0);
  IOSleep (10);
  const int on = bitCommand (kTouch, S6_SENSE_ON, nullptr, 0);
  IOLog ("s9touch: %llu ms: re-armed%s: SENSE_OFF %s, CLEAR_EVENT_STACK %s, SENSE_ON %s\n", nowMs (),
         any ? " (a finger was still down)" : "", off ? "failed" : "ok", clear ? "failed" : "ok", on ? "failed" : "ok");
}

// One event (s6sy761_report_coordinates, and sec_ts_read_event for the touch type and the chip's own resets); true if it changed a finger
bool touchEvent (const uint8_t *e, bool blind)
{
  gTouchEvents++;
  if (blind) gBlindEvents++;
  if ((e[0] & 0x03) != 0) {   // not a coordinate event
    if (gOtherLogged < 16) {
      gOtherLogged++;
      IOLog ("s9touch: %llu ms: other event %02x %02x %02x %02x %02x %02x %02x %02x%s\n", nowMs (), e[0], e[1], e[2], e[3],
             e[4], e[5], e[6], e[7], blind ? " (pin high)" : "");
    }
    // As sec_ts: boot complete with data 0x20 is the chip's watchdog reset (it senses nothing until told to again); an error event 1 is its
    // queue full, so lifts may be lost
    if (e[0] == 0x09 && e[1] == 0x00 && e[2] == 0x20) {
      const bool any = touchLiftAll ();
      const int failed = touchStart ();
      IOLog ("s9touch: %llu ms: the chip reset itself (%u times); sensing %s\n", nowMs (), ++gChipResets, failed ? "not restarted" : "restarted");
      return any;
    }
    if (e[0] == 0x05 && e[1] == 0x01) return touchLiftAll ();
    return false;
  }
  const int tid = int ((e[0] & 0x3c) >> 2) - 1;
  const unsigned state = (e[0] & 0xc0) >> 6;
  const int x = (int (e[1]) << 4) | ((e[3] & 0xf0) >> 4), y = (int (e[2]) << 4) | (e[3] & 0x0f);
  const unsigned type = (e[6] & 0xc0) >> 4 | (e[7] & 0xc0) >> 6;   // sec_ts_event_coordinate: 0 normal, 3 glove, 5 palm, 6 wet
  if (gTouchLogged < 12) {
    gTouchLogged++;
    IOLog ("s9touch: event %02x %02x %02x %02x %02x %02x %02x %02x: finger %d state %u at %d,%d\n", e[0], e[1], e[2], e[3],
           e[4], e[5], e[6], e[7], tid, state, x, y);
  }
  gLastEventMs = nowMs ();
  if ((state == 1 || state == 3) && gTimedLogged < 60) {
    gTimedLogged++;
    IOLog ("s9touch: %llu ms: finger %d %s at %d,%d, type %u, size %u x %u, z %u%s\n", nowMs (), tid, state == 1 ? "down" : "up", x, y,
           type, e[4], e[5], e[6] & 0x3f, blind ? " (pin high)" : "");
  }
  if (tid < 0 || tid >= int (kFingers)) return false;
  if (state == 1) gPalm[tid] = false;
  if (state != 3 && type == 5 && !gPalm[tid]) {
    gPalm[tid] = true;
    if (++gPalms <= 40) IOLog ("s9touch: %llu ms: finger %d is a palm at %d,%d, size %u x %u\n", nowMs (), tid, x, y, e[4], e[5]);
  }
  if (gPalm[tid]) {
    const bool was = gFingers[tid].down;
    gFingers[tid].down = false;
    if (state == 3) gPalm[tid] = false;
    return was;
  }
  if (state == 1 || state == 2) gFingers[tid] = { true, x, y };
  else if (state == 3) gFingers[tid].down = false;
  else return false;
  return true;
}

// READ_ONE_EVENT, then READ_ALL_EVENT for the rest; false if there was nothing
bool touchDrain (uint8_t *buffer, bool blind)
{
  if (bitRead (kTouch, S6_READ_ONE_EVENT, buffer, 8)) {
    gTouchErrors++;
    return false;
  }
  if (!buffer[0]) {
    gEmpty++;
    return false;
  }
  unsigned left = buffer[7] & 0x3f;
  if (left > 31) left = 0;
  if (left && bitRead (kTouch, S6_READ_ALL_EVENT, buffer + 8, left * 8)) {
    gTouchErrors++;
    left = 0;
  }
  bool changed = false;
  for (unsigned i = 0; i <= left; i++) changed |= touchEvent (buffer + 8 * i, blind);
  if (changed) touchPublish ();
  return true;
}

// s9touchpoll=<ms> (default 100, 0 off): also read the chip that often while pin 120 reads high
void touchMain (void *, wait_result_t)
{
  uint8_t buffer[32 * 8];
  uint32_t blindMs = 100;
  PE_parse_boot_argn ("s9touchpoll", &blindMs, sizeof (blindMs));
  uint32_t rearmS = 0, rearms = 0, activeDeltas = 0;
  PE_parse_boot_argn ("s9touchrearm", &rearmS, sizeof (rearmS));
  uint64_t lastRearm = 0, lastActiveDelta = 0;
  uint32_t rawMs = 0, raws = 0;
  PE_parse_boot_argn ("s9touchraw", &rawMs, sizeof (rawMs));
  uint64_t lastRaw = 0;
  IOLog ("s9touch: read loop: pin 120 every 5 ms, pin-blind read every %u ms, re-arm after %u s quiet, raw frames every %u ms\n",
         blindMs, rearmS, rawMs);
  uint64_t lastReport = nowMs (), lastBlind = lastReport, lastPass = lastReport, lastStatus = lastReport;
  uint32_t reportedEvents = ~0U, statusLogged = 0;
  uint8_t status[4] = {}, lastStatusBytes[4] = { 0xff, 0xff, 0xff, 0xff };
  for (;;) {
    const uint64_t now = nowMs ();
    // TS_STATUS once a second, logged when it changes (sec_ts's TOUCH_SYSTEM_MODE and TOUCH_MODE_STATE: mode 2 touch,
    // 5 low power; state 0 idle, 2 touch, 3 noisy)
    if (now - lastStatus >= (s9Dark (kDarkPolls) ? 60000u : 1000u)) {
      lastStatus = now;
      if (!bitRead (kTouch, S6_TS_STATUS, status, 4) && memcmp (status, lastStatusBytes, 4) && statusLogged < 120) {
        statusLogged++;
        memcpy (lastStatusBytes, status, 4);
        IOLog ("s9touch: %llu ms: status %02x %02x %02x %02x (mode %u, state %u)\n", now, status[0], status[1], status[2],
               status[3], status[0], status[1]);
      }
    }
    if (now - lastPass > gMaxGapMs) gMaxGapMs = uint32_t (now - lastPass);
    lastPass = now;
    gPasses++;
    if (!pinLevel (kTouchIrq)) {
      gPinLow++;
      if (!touchDrain (buffer, false)) IOSleep (1);   // an error, or pin 120 low with no event: let it settle
    } else if (blindMs && now - lastBlind >= blindMs && !s9Dark (kDarkPolls)) {
      lastBlind = now;
      gBlindReads++;
      if (!touchDrain (buffer, true)) IOSleep (5);
    } else {
      s9DarkSleep (kDarkPolls, 5, 250);
    }
    // Every 10 s while anything changed, else every 60 s
    if (now - lastReport >= (gTouchEvents != reportedEvents ? 10000 : 60000)) {
      lastReport = now;
      reportedEvents = gTouchEvents;
      IOLog ("s9touch: %llu ms: %u events (%u pin-blind of %u reads), %u frames, %u read errors, %u empty; %u passes, "
             "pin low %u, longest gap %u ms, status %02x %02x, palms %u, chip resets %u; sink %s\n", now, gTouchEvents, gBlindEvents, gBlindReads, gTouchFrames,
             gTouchErrors, gEmpty, gPasses, gPinLow, gMaxGapMs, lastStatusBytes[0], lastStatusBytes[1], gPalms, gChipResets, native_touch_sink ? "set" : "not set");
      gMaxGapMs = 0;
    }
    // s9touchrearm=<s>: once the chip has been quiet that long (after its last event or the last re-arm), a delta frame,
    // then a re-arm; while events come, a delta frame every 20 s (up to 6) to compare. At most 40 of each.
    // (a fresh clock: `now` is from before this pass's read, and an event read since is later than it; touch8 re-armed
    // right after every finger-down because the difference wrapped)
    const uint64_t later = nowMs (), since = gLastEventMs > lastRearm ? gLastEventMs : lastRearm;
    if (rearmS && later >= 60000 && later > since && later - since >= uint64_t (rearmS) * 1000) {
      lastRearm = later;
      if (rearms < 40) {
        rearms++;
        touchDelta ("quiet");
        touchRearm ();
      } else {
        touchRearm ();
      }
    } else if (rearmS && gLastEventMs && later - gLastEventMs < 1000 && later - lastActiveDelta >= 20000 && activeDeltas < 6) {
      lastActiveDelta = later;
      activeDeltas++;
      touchDelta ("touching");
    }
    // s9touchraw=<ms>: raw and delta frames on a timer (touchRaw)
    const uint64_t rawNow = nowMs ();
    if (rawMs && rawNow >= 30000 && rawNow - lastRaw >= rawMs && raws < 900) {
      lastRaw = rawNow;
      touchRaw (raws++);
    }
  }
}

// s9touchfake=<s>: hands-off touches, with no finger: that long after the driver starts, a swipe from right to left across
// the middle of the panel (finger 9, 20 steps 15 ms apart), then six more 10 s apart, through the same globals and sink.
// It shows whether iOS acts on the digitizer reports (s9fb's frames should change: the home screen's page moves).
void fakeMain (void *, wait_result_t)
{
  int after = 0;
  PE_parse_boot_argn ("s9touchfake", &after, sizeof (after));
  IOSleep (uint32_t (after) * 1000);
  for (int swipe = 1; swipe <= 7; swipe++) {
    IOLog ("s9touch: fake swipe %d (frames so far %u)\n", swipe, gTouchFrames);
    for (int step = 0; step <= 20; step++) {
      gFingers[9] = { true, 3600 - step * 150, 2048 };
      touchPublish ();
      IOSleep (15);
    }
    gFingers[9].down = false;
    touchPublish ();
    IOSleep (10000);
  }
}

// sysctl debug.s9touch=<n>: one swipe by finger 9 through the same globals and sink as a real one, so unlike s9hid's events it passes the
// HID driver and gets the edge mark (NativeHidInput.cpp). n is x1 y1 x2 y2, two digits each, in percent of the whole glass: 50995040 goes up
// from the bottom edge (home). 250 ms; with 100000000 added the finger rests 700 ms at the end (the app switcher). Reading gives
// the contacts that began at an edge. Not while a real finger is down.
int s9touchSysctl (struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  int v = int (native_touch_edge_stats[2]);
  const int out = SYSCTL_OUT (req, &v, sizeof (v));
  if (out || !req->newptr) return out;
  if (req->newlen != sizeof (v)) return EINVAL;
  const int in = SYSCTL_IN (req, &v, sizeof (v));
  if (in) return in;
  if (v < 0 || v >= 200000000) return EINVAL;
  for (unsigned i = 0; i < kFingers; i++) if (gFingers[i].down) return EBUSY;
  const bool rest = v >= 100000000;
  const int n = v % 100000000, x1 = n / 1000000, y1 = n / 10000 % 100, x2 = n / 100 % 100, y2 = n % 100, steps = 31;
  for (int i = 0; i <= steps; i++) {
    gFingers[9] = { true, (x1 * steps + (x2 - x1) * i) * int (kAxis - 1) / (100 * steps), (y1 * steps + (y2 - y1) * i) * int (kAxis - 1) / (100 * steps) };
    touchPublish ();
    IOSleep (8);
  }
  if (rest) IOSleep (700);
  gFingers[9].down = false;
  touchPublish ();
  IOLog ("s9touch: test swipe %d; edge mark installed %u, contacts %u, at an edge %u, skipped %u\n", v, native_touch_edge_stats[0],
         native_touch_edge_stats[1], native_touch_edge_stats[2], native_touch_edge_stats[3]);
  return 0;
}

// Level 3's power on and chip check, then the two writes and the thread; nothing is put back
void driver (void)
{
  gProbe.gcc = mapPhys (kGccBase, kGccSize, &gProbe.gccMap);
  gProbe.tlmm = mapPhys (kTlmmNorth, kTlmmSize, &gProbe.tlmmMap);
  if (!gProbe.gcc || !gProbe.tlmm) {
    IOLog ("s9touch: mapping failed\n");
    return;
  }
  bool turnedOn = false;
  int en = pmic (3, &turnedOn);
  if (en < 0 || ((en & kEnTouch) != kEnTouch && !turnedOn)) {
    IOLog ("s9touch: touch supplies off: no driver\n");
    return;
  }
  if (turnedOn) IOSleep (150);
  bitBus (kTouchSda, kTouchScl);
  touch (true);
  uint8_t boot = 0;
  if (bitRead (kTouch, S6_BOOT_STATUS, &boot, 1) || boot != kBsApplication) {
    IOLog ("s9touch: chip not in application mode (%02x): no driver\n", boot);
    return;
  }
  // s9touchfunc=<n>: the touch functions (default 0x61, touch, palm and wet, as sec_ts writes and Lineage's register reads; Linux's s6sy761 writes 1)
  PE_parse_boot_argn ("s9touchfunc", &gTouchFunc, sizeof (gTouchFunc));
  uint8_t panel[11] = {};
  if (!bitRead (kTouch, S6_PANEL_INFO, panel, 11)) {
    gTx = panel[8];
    gRx = panel[9];
  }
  IOLog ("s9touch: %u tx x %u rx channels\n", gTx, gRx);
  const int failed = touchStart ();
  uint8_t set[2] = {};
  const int readBack = bitRead (kTouch, S6_TOUCH_FUNCTION, set, 2);
  IOLog ("s9touch: TOUCH_FUNCTION %04x %s (reads %02x %02x%s), SENSE_ON %s; pin 120 %u\n", gTouchFunc & 0xffff, failed & 2 ? "failed" : "ok",
         set[0], set[1], readBack ? ", failed" : "", failed & 1 ? "failed" : "ok", pinLevel (kTouchIrq));
  // s9touchfix=1: sec_ts_fix_tmode (its fix_active_mode): state management off, then system mode touch, state touch, so
  // the chip doesn't drop to its idle scan
  int fix = 0;
  if (PE_parse_boot_argn ("s9touchfix", &fix, sizeof (fix)) && fix > 0) {
    const uint8_t off = 0, mode[2] = { 2, 2 };
    int manage = bitCommand (kTouch, S6_STATEMANAGE_ON, &off, 1);
    IOSleep (20);
    int sys = bitCommand (kTouch, S6_CHG_SYSMODE, mode, 2);
    IOSleep (20);
    IOLog ("s9touch: fixed active mode: STATEMANAGE_ON 0 %s, CHG_SYSMODE 2 2 %s\n", manage ? "failed" : "ok",
           sys ? "failed" : "ok");
  }
  thread_t thread;
  if (kernel_thread_start (touchMain, nullptr, &thread) == KERN_SUCCESS) {
    thread_deallocate (thread);
    IOLog ("s9touch: driver running (polled on pin 120)\n");
  }
  int fakeAfter = 0;
  if (PE_parse_boot_argn ("s9touchfake", &fakeAfter, sizeof (fakeAfter)) && fakeAfter > 0 &&
      kernel_thread_start (fakeMain, nullptr, &thread) == KERN_SUCCESS)
    thread_deallocate (thread);
}

void releaseAll (void)
{
  const unsigned pins[4] = { kTouchSda, kTouchScl, kPmicSda, kPmicScl };
  for (unsigned pin : pins) {
    if (gProbe.tlmm) pinRestore (pin);
  }
  if (gProbe.seMap) gProbe.seMap->release ();
  if (gProbe.wrapperMap) gProbe.wrapperMap->release ();
  if (gProbe.tlmmMap) gProbe.tlmmMap->release ();
  if (gProbe.gccMap) gProbe.gccMap->release ();
  gProbe = Probe ();
}

}  // namespace

// Matched on IOResources once IOBSD is up (s9-ufs-probe-personality.patch), and built into
// libSdm845UfsProbe.a with the UFS driver. start () does the whole probe and returns false.
SYSCTL_DECL (_debug);
SYSCTL_OID_MANUAL (_debug, OID_AUTO, s9touch, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9touchSysctl, "I", "a test swipe: x1 y1 x2 y2 in percent");

class Sdm845TouchProbe : public IOService {
  OSDeclareDefaultStructors (Sdm845TouchProbe)
public:
  bool start (IOService *provider) override;
};

OSDefineMetaClassAndStructors (Sdm845TouchProbe, IOService)

bool Sdm845TouchProbe::start (IOService *provider)
{
  int level = 0;
  if (!PE_parse_boot_argn ("s9touch", &level, sizeof (level)) || level <= 0) return false;
  if (!IOService::start (provider)) return false;
  // Level 4 is the driver: once per boot (IOKit rematches this each time IOResources changes), and it keeps its maps
  if (level >= 4) {
    static bool started;
    if (!started) {
      started = true;
      IOLog ("s9touch: driver start\n");
      driver ();
      sysctl_register_oid (&sysctl__debug_s9touch);
    }
    return false;
  }
  IOLog ("s9touch: probe start, level %d\n", level);
  run (unsigned (level));
  releaseAll ();
  return false;
}
