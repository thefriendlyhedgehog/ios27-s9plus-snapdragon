// SPDX-License-Identifier: BSD-2-Clause-Patent
// The S9+'s speakers for iOS (s9amp=; off by default). Audio, layer 3 (unixnu-s9plus/HANDOFF-ios27-usable.md, "Audio").
//
// The two Maxim MAX98512 amplifiers, the bottom speaker at 0x39 and the earpiece at 0x3a (Samsung plays it as the second stereo
// channel), sit on a bit-banged I2C bus on TLMM 62 (SDA) and 63 (SCL), NORTH tile, and take their audio over quaternary MI2S's SD1
// (TLMM 58-61). Linux on this phone drives them with linux-s9plus/patches/0012 (a MAX98512 driver modelled on max98927.c) and 0013
// (the bus and the speaker link); its register list and order are the ones used here. The bus is bit-banged as Sdm845Battery.cpp
// does on 33/34: open drain, the output value held at 0 and its enable switched.
//
// Registers are 16-bit, data 8-bit. The A revision has its ID at 0x402 (>= 0x40) and shutdown/reset at 0x400/0x401; the B revision
// moved them to 0x600 and 0x500/0x501 and shifted most others (0012's max98512_reg).
//
// Stage 1 (s9amp=1), read only: the pins as left, then each amplifier's revision ID, global shutdown and PCM RX enable. amp1
// (2026-12-14): both answer, revision 0x41 (the A revision), shut down.
//
// Stage 2, a tone (s9adsp=4, Sdm845Slpi.cpp's APR side calls these):
// - s9_amp_prepare: both amplifiers reset and set up as 0012's probe and hw_params for 48 kHz, 16-bit, two channels (I2S, clock
//   consumer, BCLK 32 per frame; the bottom speaker plays the left channel, the earpiece the right), and quaternary MI2S's pins 58-61
//   to function 1 (qua_mi2s), 8 mA, no pull, as the S9 tree's quat-mi2s(-sd0/-sd1)-active states;
// - s9_amp_power: 0012's DAPM event: speaker gain, volume, amplifier enable, global enable (or the reverse);
// - s9_audio_dma: the ADSP reads ASM buffers through the apps SMMU as stream 0x1821 (the S9 tree's q6asm-dais iommus). It gets an
//   identity map of DRAM through a context bank of its own, as Sdm845Wifi.cpp's smmuSetup does for 0x1c11, and a buffer of 25 ms
//   (1200 frames) of a 1 kHz sine at -12 dBFS on both channels, which repeats seamlessly, so the same buffer is written again and again.

#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <pexpert/pexpert.h>
#include <kern/thread.h>
#include <kern/clock.h>

namespace {
constexpr unsigned kSda = 62, kScl = 63;
constexpr uint64_t kPinsBase = 0x03900000 + 0x1000 * kSda, kPinsSize = 0x2000;
constexpr uint32_t kCfgPull = 3, kCfgPullUp = 3, kCfgFunc = 0xfU << 2, kCfgDrive = 7U << 6, kCfgOe = 1U << 9;
constexpr uint32_t kIoIn = 1, kIoOut = 2;
constexpr uint32_t kHalfUs = 5, kStretchUs = 20000;   // about 100 kHz
constexpr uint8_t kAmps[2] = {0x39, 0x3a};
const char *const kAmpNames[2] = {"bottom speaker", "earpiece"};

IOMemoryMap *gPinsMap;
volatile uint32_t *gPins;
bool gStuck;

volatile uint32_t &cfg(unsigned pin) {return gPins[(0x1000 * (pin - kSda)) / 4];}
volatile uint32_t &io(unsigned pin) {return gPins[(0x1000 * (pin - kSda) + 4) / 4];}
void put32(volatile uint32_t &r, uint32_t v) {__asm__ volatile("dsb sy" ::: "memory"); r = v; __asm__ volatile("dsb sy" ::: "memory");}
void spinUs(uint32_t us) {uint64_t deadline; clock_interval_to_deadline(us, kMicrosecondScale, &deadline); while (mach_absolute_time() < deadline) {}}
bool level(unsigned pin) {return io(pin) & kIoIn;}
void low(unsigned pin) {put32(cfg(pin), cfg(pin) | kCfgOe);}
void release(unsigned pin) {put32(cfg(pin), cfg(pin) & ~kCfgOe);}
void half() {spinUs(kHalfUs);}

void sclHigh() {
    release(kScl);
    if (level(kScl) || gStuck) return;
    uint64_t deadline;
    clock_interval_to_deadline(kStretchUs, kMicrosecondScale, &deadline);
    while (!level(kScl) && mach_absolute_time() < deadline) spinUs(1);
    if (!level(kScl)) gStuck = true;
}
void start() {release(kSda); sclHigh(); half(); low(kSda); half(); low(kScl); half();}
void stop() {low(kSda); half(); sclHigh(); half(); release(kSda); half();}
bool put(uint8_t byte) {
    for (int i = 7; i >= 0; i--) {
        if (byte & (1U << i)) release(kSda); else low(kSda);
        half(); sclHigh(); half(); low(kScl);
    }
    release(kSda); half(); sclHigh(); half();
    const bool ack = !level(kSda);
    low(kScl); half();
    return ack;
}
uint8_t get(bool ack) {
    uint8_t byte = 0;
    release(kSda);
    for (int i = 0; i < 8; i++) {half(); sclHigh(); half(); byte = uint8_t((byte << 1) | (level(kSda) ? 1 : 0)); low(kScl);}
    if (ack) low(kSda);
    half(); sclHigh(); half(); low(kScl); release(kSda); half();
    return byte;
}
void busClear() {
    gStuck = false;
    for (int i = 0; i < 9 && !level(kSda) && level(kScl); i++) {low(kScl); half(); sclHigh(); half();}
    low(kSda); half(); sclHigh(); half(); release(kSda); half();
}

// A 16-bit register read: 0 on success, else 1 address/register NAKed, 2 read address NAKed, 3 SCL held low. Tried three times.
int readOnce(uint8_t address, uint16_t reg, uint8_t *value) {
    gStuck = false;
    start();
    if (!put(uint8_t(address << 1)) || !put(uint8_t(reg >> 8)) || !put(uint8_t(reg))) {stop(); return 1;}
    start();
    if (!put(uint8_t((address << 1) | 1))) {stop(); return 2;}
    *value = get(false);
    stop();
    return gStuck ? 3 : 0;
}
int readReg(uint8_t address, uint16_t reg, uint8_t *value) {
    int r = 0;
    for (int attempt = 0; attempt < 3; attempt++) {
        if (!(r = readOnce(address, reg, value))) return 0;
        busClear();
        spinUs(200);
    }
    return r;
}

// A 16-bit register write: START, the address with W, the register, the value, STOP. 0 on success.
int writeOnce(uint8_t address, uint16_t reg, uint8_t value) {
    gStuck = false;
    start();
    const bool ok = put(uint8_t(address << 1)) && put(uint8_t(reg >> 8)) && put(uint8_t(reg)) && put(value);
    stop();
    return !ok ? 1 : gStuck ? 3 : 0;
}
unsigned gWriteFails;
int writeReg(uint8_t address, uint16_t reg, uint8_t value) {
    int r = 0;
    for (int attempt = 0; attempt < 3; attempt++) {
        if (!(r = writeOnce(address, reg, value))) return 0;
        busClear();
        spinUs(200);
    }
    gWriteFails++;
    return r;
}
int updateReg(uint8_t address, uint16_t reg, uint8_t mask, uint8_t value) {
    uint8_t old = 0;
    if (int r = readReg(address, reg, &old)) {gWriteFails++; return r;}
    return writeReg(address, reg, uint8_t((old & ~mask) | (value & mask)));
}

unsigned gLevel;

bool mapPins() {
    if (gPins) return true;
    IODeviceMemory *d = IODeviceMemory::withRange(kPinsBase, kPinsSize);
    gPinsMap = d ? d->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
    OSSafeReleaseNULL(d);
    if (!gPinsMap) {IOLog("s9amp: no pin mapping\n"); return false;}
    gPins = reinterpret_cast<volatile uint32_t *>(gPinsMap->getVirtualAddress());
    return true;
}
void busPins() {
    // GPIOs, output value 0 (driven only while OE is set), 2 mA, with their pull-ups, as 0013's amp-i2c-state plus the pull-up
    for (unsigned pin = kSda; pin <= kScl; pin++) {
        put32(io(pin), io(pin) & ~kIoOut);
        put32(cfg(pin), (cfg(pin) & ~(kCfgPull | kCfgFunc | kCfgDrive | kCfgOe)) | kCfgPullUp);
    }
    spinUs(100);
}

// Samsung's probe-time settings (0012's max98512_init), A-revision addresses
const uint16_t kInit[][2] = {
    {0x003c, 0x00}, {0x001c, 0xff}, {0x001d, 0xff}, {0x0036, 0x01}, {0x003d, 0xf7}, {0x003e, 0x1c}, {0x0040, 0x3e}, {0x003f, 0x01},
    {0x0041, 0x07}, {0x0042, 0x00}, {0x0043, 0x0b}, {0x0044, 0x02}, {0x0045, 0x02}, {0x0046, 0x02}, {0x0047, 0x0c}, {0x0048, 0x0c},
    {0x0049, 0x0c}, {0x004e, 0x10}, {0x0050, 0x07}, {0x0053, 0xff}, {0x0058, 0xa0}, {0x0059, 0x40}, {0x005a, 0x20}, {0x005c, 0x0f},
    {0x005d, 0x76}, {0x0070, 0x3e}, {0x0071, 0x06}, {0x0072, 0x00}, {0x0073, 0x00}, {0x0074, 0x3e}, {0x0075, 0x09}, {0x0076, 0x00},
    {0x0077, 0x00}, {0x0078, 0x3e}, {0x0079, 0x0c}, {0x007a, 0x00}, {0x007b, 0x00}, {0x007c, 0x00}, {0x007d, 0x00}, {0x0080, 0x0a},
    {0x0084, 0x01}, {0x0085, 0x10}, {0x0086, 0x05}, {0x0088, 0x01}, {0x0021, 0x00}, {0x003b, 0x05}, {0x0087, 0x02},
};
bool gAmpOk[2];

// Quaternary MI2S: SCK 58, WS 59, SD0 60, SD1 61 (NORTH tile), function 1, 8 mA, no pull
void mi2sPins() {
    IODeviceMemory *d = IODeviceMemory::withRange(0x03900000 + 0x1000 * 58, 0x4000);
    IOMemoryMap *m = d ? d->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
    OSSafeReleaseNULL(d);
    if (!m) {IOLog("s9amp: no MI2S pin mapping\n"); return;}
    volatile uint32_t *p = reinterpret_cast<volatile uint32_t *>(m->getVirtualAddress());
    char before[120] = {};
    for (unsigned i = 0; i < 4; i++) {
        volatile uint32_t &c = p[0x1000 * i / 4];
        const size_t used = strlen(before);
        snprintf(before + used, sizeof before - used, " %u:%x", 58 + i, c);
        put32(c, (c & ~(kCfgPull | kCfgFunc | kCfgDrive | kCfgOe)) | 1u << 2 | 3u << 6);
    }
    IOLog("s9amp: MI2S pins were%s; now %x %x %x %x\n", before, p[0], p[0x400], p[0x800], p[0xc00]);
    // left mapped: the pins stay so for the run
}

// ---- The ADSP's DMA: stream 0x1821 through its own SMMU bank ----
constexpr uint64_t kSmmu = 0x15000000;
constexpr uint32_t kSid = 0x1821;
IOMemoryMap *gSmmuMap;
volatile uint32_t *gSmmu;
unsigned gBank = ~0u, gPages;
uint32_t sRd(uint32_t o) {return gSmmu[o / 4];}
void sWr(uint32_t o, uint32_t v) {__asm__ volatile("dsb sy" ::: "memory"); gSmmu[o / 4] = v; __asm__ volatile("dsb sy" ::: "memory");}
uint32_t cbRd(uint32_t o) {return sRd((gPages + gBank) * 4096 + o);}
void cbWr(uint32_t o, uint32_t v) {sWr((gPages + gBank) * 4096 + o, v);}
IOBufferMemoryDescriptor *gSmmuTable, *gTone;
constexpr uint32_t kToneBytes = 0x20000;   // the tone uses the first 8 KiB, playback (s9adsp=5) the first 64 KiB as its ring, the microphone the rest
unsigned gVolumeLevel = 0x34;

bool smmuSetup() {
    IODeviceMemory *d = IODeviceMemory::withRange(kSmmu, 0x80000);
    gSmmuMap = d ? d->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
    OSSafeReleaseNULL(d);
    if (!gSmmuMap) return false;
    gSmmu = reinterpret_cast<volatile uint32_t *>(gSmmuMap->getVirtualAddress());
    const uint32_t cr0 = sRd(0), idr0 = sRd(0x20), idr1 = sRd(0x24);
    const unsigned groups = idr0 & 255, banks = idr1 & 255;
    gPages = 1u << (((idr1 >> 28) & 7) + 1);
    if ((idr1 >> 31) || !groups || banks < 2 || (gPages + banks) * 4096u > 0x80000u) {IOLog("s9amp: smmu: idr1 %#x\n", idr1); return false;}
    uint64_t used[4] = {};
    unsigned slot = ~0u, freeSlot = ~0u;
    for (unsigned i = 0; i < groups; ++i) {
        const uint32_t smr = sRd(0x800 + 4 * i);
        if (!(smr & 0x80000000u)) {if (freeSlot == ~0u) freeSlot = i; continue;}
        const uint32_t s2cr = sRd(0xc00 + 4 * i);
        if (((s2cr >> 16) & 3) == 0) used[(s2cr & 255) / 64] |= 1ull << ((s2cr & 255) % 64);
        if (((((smr & 0x7fff) ^ kSid) & ~((smr >> 16) & 0x7fff)) & 0x7fff) == 0) slot = i;
    }
    IOLog("s9amp: smmu: cr0 %#x, %u groups, %u banks; sid %#x %s smr%u %#x s2cr %#x; first free smr %u\n", cr0, groups, banks, kSid,
          slot == ~0u ? "has no group," : "in", slot, slot == ~0u ? 0 : sRd(0x800 + 4 * slot), slot == ~0u ? 0 : sRd(0xc00 + 4 * slot), freeSlot);
    for (unsigned b = banks - 1; b-- > 2;) {
        if ((used[b / 64] >> (b % 64)) & 1) continue;
        if (sRd((gPages + b) * 4096) & 1u) continue;
        gBank = b;
        break;
    }
    if (gBank == ~0u) {IOLog("s9amp: smmu: no free bank\n"); return false;}
    gSmmuTable = IOBufferMemoryDescriptor::withOptions((IOOptionBits)kIODirectionInOut | (IOOptionBits)kIOMemoryPhysicallyContiguous, 4096, 4096);
    if (!gSmmuTable || gSmmuTable->prepare() != kIOReturnSuccess) return false;
    uint64_t *table = static_cast<uint64_t *>(gSmmuTable->getBytesNoCopy());
    bzero(table, 4096);
    // T0SZ 28: 64 GiB from a level 1 table, 1 GiB blocks from 2 GiB: AF, outer shareable, read/write, attribute 0 (non-cacheable)
    for (uint64_t i = 2; i < 64; ++i) table[i] = i << 30 | 1ull << 10 | 2ull << 8 | 1ull << 6 | 1ull;
    for (uintptr_t at = reinterpret_cast<uintptr_t>(table); at < reinterpret_cast<uintptr_t>(table) + 4096; at += 64)
        __asm__ volatile("dc civac, %0" :: "r"(at) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
    const uint64_t tablePa = gSmmuTable->getPhysicalSegment(0, nullptr, 0);
    sWr(0x1800 + 4 * gBank, 1);                                   // CBA2R: AArch64
    sWr(0x1000 + 4 * gBank, 1u << 16 | 0xfu << 12 | 3u << 8);     // CBAR: stage 1 with stage 2 bypass
    cbWr(0x10, 2u | 7u << 15);                                    // TCR2: 40-bit output
    cbWr(0x30, 28u | 1u << 8 | 1u << 10 | 3u << 12 | 1u << 23);   // TCR: walks cacheable inner shareable, 4 KiB, no TTBR1
    cbWr(0x20, (uint32_t)tablePa); cbWr(0x24, (uint32_t)(tablePa >> 32));
    cbWr(0x28, 0); cbWr(0x2c, 0);
    cbWr(0x38, 0x44); cbWr(0x3c, 0);                              // MAIR: attribute 0, Normal non-cacheable
    cbWr(0x618, 0);
    cbWr(0x7f0, 0);
    for (unsigned i = 0; i < 1000 && (cbRd(0x7f4) & 1u); ++i) spinUs(10);
    cbWr(0x58, cbRd(0x58));
    cbWr(0x0, 1u | 1u << 1 | 1u << 2 | 1u << 5 | 1u << 6 | 1u << 12);   // M, TRE, AFE, CFRE, CFIE, ASIDPNE
    if (slot == ~0u) {
        if (freeSlot == ~0u) {IOLog("s9amp: smmu: no free smr\n"); return false;}
        slot = freeSlot;
        sWr(0xc00 + 4 * slot, gBank);
        sWr(0x800 + 4 * slot, 0x80000000u | kSid);               // mask 0: this stream only
    } else {
        sWr(0xc00 + 4 * slot, gBank);
    }
    const uint32_t smr = sRd(0x800 + 4 * slot), s2cr = sRd(0xc00 + 4 * slot);
    IOLog("s9amp: smmu: smr%u %#x s2cr %#x, cb%u sctlr %#x, table %#llx\n", slot, smr, s2cr, gBank, cbRd(0), tablePa);
    return (smr & 0x80000000u) && (s2cr & 255) == gBank && ((s2cr >> 16) & 3) == 0 && (cbRd(0) & 1u);
}

const int16_t kSine[48] = {0, 1069, 2120, 3135, 4096, 4987, 5793, 6499, 7094, 7568, 7913, 8122, 8192, 8122, 7913, 7568, 7094, 6499, 5793,
                           4987, 4096, 3135, 2120, 1069, 0, -1069, -2120, -3135, -4096, -4987, -5793, -6499, -7094, -7568, -7913, -8122,
                           -8192, -8122, -7913, -7568, -7094, -6499, -5793, -4987, -4096, -3135, -2120, -1069};

void ampThread(void *, wait_result_t) {
    IODeviceMemory *d = IODeviceMemory::withRange(kPinsBase, kPinsSize);
    gPinsMap = d ? d->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
    OSSafeReleaseNULL(d);
    if (!gPinsMap) {IOLog("s9amp: no pin mapping\n"); return;}
    gPins = reinterpret_cast<volatile uint32_t *>(gPinsMap->getVirtualAddress());
    for (unsigned pin = kSda; pin <= kScl; pin++) {
        const uint32_t c = cfg(pin), v = io(pin);
        IOLog("s9amp: pin %u as left: cfg %x (func %u, pull %u, drive %u mA, oe %u) io %x (in %u)\n", pin, c, (c >> 2) & 15, c & 3,
              2 * (((c >> 6) & 7) + 1), (c >> 9) & 1, v, v & kIoIn);
    }
    // GPIOs, output value 0 (driven only while OE is set), 2 mA, with their pull-ups, as 0013's amp-i2c-state plus the pull-up
    for (unsigned pin = kSda; pin <= kScl; pin++) {
        put32(io(pin), io(pin) & ~kIoOut);
        put32(cfg(pin), (cfg(pin) & ~(kCfgPull | kCfgFunc | kCfgDrive | kCfgOe)) | kCfgPullUp);
    }
    spinUs(100);
    IOLog("s9amp: bus idle: sda %u scl %u\n", level(kSda), level(kScl));
    busClear();
    for (unsigned a = 0; a < 2; a++) {
        uint8_t revA = 0, revB = 0, shdn = 0, rx = 0;
        const int ra = readReg(kAmps[a], 0x0402, &revA);
        const int rb = readReg(kAmps[a], 0x0600, &revB);
        const bool isB = !ra && revA < 0x40 && !rb;
        const int rs = readReg(kAmps[a], isB ? 0x0500 : 0x0400, &shdn);
        const int rr = readReg(kAmps[a], isB ? 0x001b : 0x0018, &rx);
        IOLog("s9amp: %#x (%s): rev 0x402 %#x (%d), 0x600 %#x (%d): MAX98512%s; global shutdown %#x (%d), pcm rx enable %#x (%d)\n",
              kAmps[a], kAmpNames[a], revA, ra, revB, rb, ra && rb ? " not answering" : isB ? "B" : "", shdn, rs, rx, rr);
    }
}
}

// tone9: the WCD9340 codec on SLIMbus (DT slim@1/codec@1,0): its 9.6 MHz MCLK is the PMIC's LN_BB_CLK2, an RPMh VRM clock
// ("lnbclka2", enabled by 1 at +4, as clk-rpmh.c), its supplies pm8998 S4 (1.8 V, always on), its reset GPIO 64 (NORTH tile),
// driven low then high, 20 ms each (mfd/wcd934x.c). Under Linux it enumerated on the bus 50 ms after the ADSP's master
// capability; the ADSP's AFE, which owns the bus's ports, may wait for it.
extern "C" uint32_t s9_cmd_db_addr(const char *name);
extern "C" bool s9_rpmh_send(uint32_t addr, uint32_t data, bool read, uint32_t *response);
extern "C" void s9_codec_power(void) {
    const uint32_t clk = s9_cmd_db_addr("lnbclka2");
    uint32_t before = 0, after = 0;
    bool rb = false, w = false, ra = false;
    if (clk) {
        rb = s9_rpmh_send(clk + 4, 0, true, &before);
        w = s9_rpmh_send(clk + 4, 1, false, nullptr);
        ra = s9_rpmh_send(clk + 4, 0, true, &after);
    }
    IOLog("s9amp: codec: lnbclka2 at %#x: enable %#x (%d) -> 1 (%d) -> %#x (%d)\n", clk, before, rb, w, after, ra);
    IODeviceMemory *d = IODeviceMemory::withRange(0x03900000 + 0x1000 * 64, 0x1000);
    IOMemoryMap *m = d ? d->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
    OSSafeReleaseNULL(d);
    if (!m) {IOLog("s9amp: codec: no reset pin mapping\n"); return;}
    volatile uint32_t *p = reinterpret_cast<volatile uint32_t *>(m->getVirtualAddress());
    const uint32_t c0 = p[0], io0 = p[1];
    put32(p[1], io0 & ~2u);                                                            // out low
    put32(p[0], (c0 & ~(kCfgPull | kCfgFunc | kCfgDrive)) | kCfgOe);                   // GPIO, 2 mA, no pull, output
    IODelay(20000);
    put32(p[1], p[1] | 2u);                                                            // reset released
    IODelay(20000);
    IOLog("s9amp: codec: reset pin 64 was cfg %#x io %#x; now cfg %#x io %#x\n", c0, io0, p[0], p[1]);
    m->release();
}

extern "C" void s9_amp_probe(void) {
    if (!PE_parse_boot_argn("s9amp", &gLevel, sizeof gLevel) || !gLevel) return;
    thread_t thread = nullptr;
    if (kernel_thread_start(ampThread, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
}

// Both amplifiers reset and set for 48 kHz, 16-bit, two channels (0012's probe and hw_params); the MI2S pins muxed. The number of
// amplifiers set up.
extern "C" int s9_amp_prepare(void) {
    if (!mapPins()) return 0;
    busPins();
    busClear();
    int ready = 0;
    for (unsigned a = 0; a < 2; a++) {
        const uint8_t addr = kAmps[a];
        uint8_t rev = 0;
        if (readReg(addr, 0x0402, &rev) || rev < 0x40) {IOLog("s9amp: %#x: revision %#x: not an A revision, left alone\n", addr, rev); continue;}
        writeReg(addr, 0x0401, 0x01);   // soft reset
        IOSleep(11);
        const unsigned before = gWriteFails;
        for (auto &r : kInit) writeReg(addr, r[0], (uint8_t)r[1]);
        updateReg(addr, 0x0020, 0xc0 | 0x38 | 0x04, 1u << 6);         // 16-bit slots, I2S, normal BCLK edge
        updateReg(addr, 0x0021, 0x03, 0);                              // clock consumer
        writeReg(addr, 0x0018, a ? 0x02 : 0x01);                       // RX: the right channel or the left
        writeReg(addr, 0x0025, a ? 0x41 : 0x00);
        writeReg(addr, 0x0026, a ? 0x01 : 0x00);
        updateReg(addr, 0x0023, 0x0f, 8);                              // 48 kHz
        updateReg(addr, 0x0024, 0xff, 0x88);
        updateReg(addr, 0x0022, 0x0f, 2);                              // BCLK 32 per frame
        uint8_t mode = 0, rx = 0, sr = 0, clk = 0;
        readReg(addr, 0x0020, &mode); readReg(addr, 0x0018, &rx); readReg(addr, 0x0024, &sr); readReg(addr, 0x0022, &clk);
        IOLog("s9amp: %#x (%s) set up: mode %#x rx %#x sr %#x clk %#x, %u write failures\n", addr, kAmpNames[a], mode, rx, sr, clk,
              gWriteFails - before);
        if (gWriteFails == before) {gAmpOk[a] = true; ready++;}
    }
    mi2sPins();
    return ready;
}

// 0012's POST_PMU (on) and POST_PMD (off). volume 0x34 and speaker gain 1 are its quiet start.
extern "C" void s9_amp_power(int on) {
    for (unsigned a = 0; a < 2; a++) {
        if (!gAmpOk[a]) continue;
        const uint8_t addr = kAmps[a];
        if (on) {
            updateReg(addr, 0x003a, 0x07, 1);
            updateReg(addr, 0x0035, 0x7f, (uint8_t)gVolumeLevel);
            updateReg(addr, 0x0038, 0x81, 0x81);
            updateReg(addr, 0x0400, 0x01, 0x01);
        } else {
            updateReg(addr, 0x0400, 0x01, 0);
            updateReg(addr, 0x0038, 0x01, 0);
        }
    }
}

// The amplifiers' state: global enable, amp enable and the raw interrupt and state registers (0x01-0x0b)
extern "C" void s9_amp_report(const char *when) {
    for (unsigned a = 0; a < 2; a++) {
        if (!gAmpOk[a]) continue;
        uint8_t v[12] = {}, g = 0, en = 0;
        for (unsigned r = 1; r < 12; r++) readReg(kAmps[a], (uint16_t)r, &v[r]);
        readReg(kAmps[a], 0x0400, &g); readReg(kAmps[a], 0x0038, &en);
        IOLog("s9amp: %s: %#x: global %#x amp %#x; 01-0b: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n", when, kAmps[a], g,
              en, v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11]);
    }
}

// The tone's buffer, reachable by the ADSP as stream 0x1821 (an identity map): its physical address, or 0. *bytes: one period.
extern "C" uint64_t s9_audio_dma(uint32_t *bytes) {
    if (!smmuSetup()) {IOLog("s9amp: smmu setup failed\n"); return 0;}
    gTone = IOBufferMemoryDescriptor::withOptions((IOOptionBits)kIODirectionInOut | (IOOptionBits)kIOMemoryPhysicallyContiguous, kToneBytes, 4096);
    if (!gTone || gTone->prepare() != kIOReturnSuccess) return 0;
    int16_t *s = static_cast<int16_t *>(gTone->getBytesNoCopy());
    bzero(s, kToneBytes);
    for (unsigned f = 0; f < 1200; f++) s[2 * f] = s[2 * f + 1] = kSine[f % 48];
    for (uintptr_t at = reinterpret_cast<uintptr_t>(s); at < reinterpret_cast<uintptr_t>(s) + kToneBytes; at += 64)
        __asm__ volatile("dc civac, %0" :: "r"(at) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
    *bytes = 1200 * 4;
    // tone24: the ADSP takes an address's top 32 bits as the stream's low SID bits and translates only the bottom 32 (the S9
    // tree's msm-audio-ion: smmu-version 2, qcom,smmu-sid-mask <0 0xf>, address = iova | (0x1821 & 0xf) << 32). A buffer at
    // 0x10b0d0000 was read as stream 0x1821, address 0x0b0d0000, which the table didn't map, and the phone reset (tone20-23).
    // So the table's unused first 1 GiB block maps the 1 GiB that holds the buffer, and the ADSP gets its offset in it | 1 << 32.
    const uint64_t pa = gTone->getPhysicalSegment(0, nullptr, 0);
    if (!pa || (pa >> 30) != ((pa + kToneBytes - 1) >> 30)) {IOLog("s9amp: buffer %#llx crosses a 1 GiB line\n", pa); return 0;}
    uint64_t *table = static_cast<uint64_t *>(gSmmuTable->getBytesNoCopy());
    table[0] = (pa & ~0x3fffffffull) | 1ull << 10 | 2ull << 8 | 1ull << 6 | 1ull;
    __asm__ volatile("dc civac, %0" :: "r"(table) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
    cbWr(0x618, 0);
    cbWr(0x7f0, 0);
    for (unsigned i = 0; i < 1000 && (cbRd(0x7f4) & 1u); ++i) spinUs(10);
    const uint64_t adsp = (pa & 0x3fffffffull) | (uint64_t)(kSid & 0xf) << 32;
    IOLog("s9amp: buffer at %#llx; the ADSP gets %#llx (stream 0x1821, block 0 -> %#llx)\n", pa, adsp, pa & ~0x3fffffffull);
    return adsp;
}

extern "C" int16_t *s9_audio_buffer(uint32_t *size) {
    *size = gTone ? kToneBytes : 0;
    return gTone ? static_cast<int16_t *>(gTone->getBytesNoCopy()) : nullptr;
}
extern "C" void s9_amp_volume(unsigned level) {gVolumeLevel = level;}

// The SMMU bank's fault state, if a fault was taken
extern "C" void s9_audio_dma_report(const char *when) {
    if (gBank == ~0u) return;
    IOLog("s9amp: smmu %s: cb%u fsr %#x far %#x%08x fsynr0 %#x\n", when, gBank, cbRd(0x58), cbRd(0x64), cbRd(0x60), cbRd(0x68));
    // tone8: the global fault state: an unmatched stream (sGFSR bit 1, USF) from the ADSP's own audio DMA would stall AFE.
    // sGFAR 0x40, sGFSR 0x48, sGFSYNR0 0x50, sGFSYNR1 0x54 (the stream ID in 15:0), sGFSYNR2 0x58
    const uint32_t gfsr = sRd(0x48);
    IOLog("s9amp: smmu %s: global fsr %#x far %#x%08x synr0 %#x synr1 %#x (stream %#x) synr2 %#x\n", when, gfsr, sRd(0x44), sRd(0x40),
          sRd(0x50), sRd(0x54), sRd(0x54) & 0xffff, sRd(0x58));
    if (gfsr) sWr(0x48, gfsr);
}
