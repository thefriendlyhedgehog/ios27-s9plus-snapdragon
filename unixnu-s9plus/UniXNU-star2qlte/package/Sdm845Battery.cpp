// SPDX-License-Identifier: BSD-2-Clause-Patent
// The battery of the S9+ for iOS (s9batt, on unless s9batt=0): the MAX77705's fuel gauge and charger status, read over I2C every
// 10 s, logged as "s9batt:" lines and published as an IOPMPowerSource (s9batt=1 logs only).
//
// The bus (Lineage's live DT, 2026-11-21): i2c@a98000 (QUPv3 wrapper 1, serial engine 14, i2c-31 in Lineage), pins TLMM 33 (SDA) and
// 34 (SCL), function qup14 when the engine drives them, external pull-ups (the active state is bias-disable). On it, the MAX77705's
// PMIC (0x66), charger (0x69), fuel gauge (0x36), USB-C (0x25) and debug (0x62) addresses. Its interrupt (PM8998 GPIO 11) isn't used:
// this polls. As touch found for engine 3, firmware leaves these engines for GPI DMA, so the bus is bit-banged on the two pins
// (open drain: the output held at 0 and its enable switched), as Sdm845TouchProbe does on 31/32.
//
// CHARGING (s9chg, 2026-12-23). Until then this file only read, and charging under iOS stopped about 80 s after Lineage let go: Samsung's
// driver arms the charger's watchdog (CNFG_00 bit 4), nobody reset it, and the charger turned itself off (CHG_DTLS b) for the rest of the
// boot, cable or not (every run from 2026-12-11 on: about 1340 mA for the first minute, then 0). Now, every reading:
// - the battery's, charger's and USB port's thermistors are read through the PM8998's ADC. The gauge's own temperature register only holds
//   what the host writes to it (it read 37.0 C through a whole night), so the battery's goes there, as Samsung's driver does;
// - the watchdog is reset only after a good battery temperature. If the sensor, the bus or this thread stops, the charger does too;
// - currents, the float voltage and the temperature limits are Samsung's for this board (its DT's battery node, Lineage's live tree);
// - a charger that can do 9 V is asked for it: USB PD by its list of supplies, Samsung's AFC, then QC 2.0. The MAX77705's own
//   controller (0x25) runs those protocols; this gives it one command and reads the answer.
// s9chg=0 (or debug.s9chg) reads only, 1 charges without asking for 9 V, 2 is the default.
//
// A register read is START, the address with W, the register number, a repeated START, the address with R, the data, STOP. The charger's
// interrupt register (0xB0) is cleared by a read, so it isn't read; the USB-C controller's (0x02) is, to see a command's answer.
//
// Registers (mainline include/linux/mfd/max77705-private.h, include/linux/power/max77705_charger.h, drivers/power/supply/
// max77705_charger.c; checked against Lineage's fg_data dump and battery uevent on this phone, 2026-11-21):
// - fuel gauge (0x36, 16-bit, LSB first; ModelGauge m5): 0x06 RepSOC (1/256 %), 0x09 VCell (78.125 uV), 0x0A Current and 0x0B
//   AvgCurrent (signed, 1.5625 uV / Rsense; fg_resistor 2 in the DT, a 5 mOhm sense resistor, so 312.5 uA, positive into the
//   battery), 0x08 Temp (signed, 1/256 C), 0x05 RepCap, 0x10 FullCapRep, 0x18 DesignCap (5 uVh / 5 mOhm = 1 mAh), 0x11 TTE and
//   0x20 TTF (5.625 s; 0xffff none), 0xFF VFSOC (1/256 %), 0x00 Status;
// - charger (0x69, bytes): 0xB2 CHG_INT_OK (bit 6 CHGIN_OK, 5 WCIN_OK, 4 CHG_OK, 3 BAT_OK), 0xB3 DETAILS_00 (CHGIN_DTLS 6:5, 3 =
//   VBUS valid; WCIN_DTLS 4:3), 0xB4 DETAILS_01 (BAT_DTLS 6:4, 3 good; CHG_DTLS 3:0: 0 precharge, 1 fast CC, 2 fast CV, 3 top-off,
//   4 done, 5-7 not charging, 8/A/B off), 0xB5 DETAILS_02, 0xB7 CNFG_00 (bit 0 CHG, 2 BUCK, 4 WDTEN);
// - PMIC (0x66): 0x00 PMIC ID, 0x01 revision.
// Lineage, plugged in and full: RepSOC 99.95 %, 4326 mV, -13 mA, 29.3 C, RepCap 3358 / FullCapRep 3396 / DesignCap 3303 mAh;
// INT_OK df, DETAILS e0/38/00, CNFG_00 14 (Samsung's driver had stopped charging at full and set the charger's watchdog).
//
// iOS (powerd, 21H461; its strings list the keys): an IOPMPowerSource attached to the platform with CurrentCapacity (percent) of
// MaxCapacity (100), IsCharging, ExternalConnected, ExternalChargeCapable, BatteryInstalled, AtCriticalLevel, Voltage (mV),
// Amperage and InstantAmperage (mA), Temperature (0.01 C), TimeRemaining (min), FullyCharged, AppleRawCurrentCapacity,
// AppleRawMaxCapacity, NominalChargeCapacity and DesignCapacity (mAh), AdapterDetails; updateStatus tells powerd. As sheng's
// ShengBattery.cpp does. The percentage is RepSOC, rounded; Samsung's own UI percentage is RepSOC scaled by its learned
// capacity_max, so the two can differ by a point or two. It is published only from a reading that looks sane (see sane()).
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/pwr_mgt/IOPM.h>
#include <IOKit/pwr_mgt/IOPMPowerSource.h>
#include <sys/errno.h>
#include <sys/sysctl.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSSymbol.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <pexpert/pexpert.h>
#include "S9Dark.h"

extern "C" {
void native_s9_batt_start(void);
void native_s9_battery_cable(int present);
}

namespace {
// TLMM's NORTH tile (pinctrl@3400000 + 0x500000), 0x1000 a pin: CFG +0, IN_OUT +4. Only pins 33 and 34 are mapped.
constexpr unsigned kSda = 33, kScl = 34;
// The cable, from the PM8998 PON's USB_IN bit (Sdm845Buttons.cpp reads it every 30 ms and calls native_s9_battery_cable): -1 until
// it has, then 0 or 1. It decides ExternalConnected over the charger's VBUS details, which lag the plug by a reading or more
// (use1: "Not Charging" shown for a while after the cable came out); gCableSeq wakes the reading thread on a change.
volatile int gCable = -1;
volatile uint32_t gCableSeq;
constexpr uint64_t kPinsBase = 0x03900000 + 0x1000 * kSda, kPinsSize = 0x2000;
constexpr uint32_t kCfgPull = 3, kCfgPullUp = 3, kCfgFunc = 0xfU << 2, kCfgDrive = 7U << 6, kCfgOe = 1U << 9;
constexpr uint32_t kIoIn = 1, kIoOut = 2;
constexpr uint32_t kHalfUs = 5, kStretchUs = 20000;   // about 100 kHz
constexpr uint8_t kFg = 0x36, kChg = 0x69, kPmic = 0x66, kUsbc = 0x25;
constexpr unsigned kPeriodMs = 10000, kPublishEvery = 6;   // a reading every 10 s; updateStatus at least every 60 s

IOMemoryMap *gPinsMap;
volatile uint32_t *gPins;
bool gStuck;

volatile uint32_t &cfg(unsigned pin) { return gPins[(0x1000 * (pin - kSda)) / 4]; }
volatile uint32_t &io(unsigned pin) { return gPins[(0x1000 * (pin - kSda) + 4) / 4]; }
void put32(volatile uint32_t &r, uint32_t v)
{
  __asm__ volatile("dsb sy" ::: "memory");
  r = v;
  __asm__ volatile("dsb sy" ::: "memory");
}

// Short waits spin on the counter (IODelay sleeps on a timer when interrupts are on, far too coarse here)
void spinUs(uint32_t us)
{
  uint64_t deadline;
  clock_interval_to_deadline(us, kMicrosecondScale, &deadline);
  while (mach_absolute_time() < deadline) {}
}

bool level(unsigned pin) { return io(pin) & kIoIn; }
void low(unsigned pin) { put32(cfg(pin), cfg(pin) | kCfgOe); }
void release(unsigned pin) { put32(cfg(pin), cfg(pin) & ~kCfgOe); }
void half() { spinUs(kHalfUs); }

void sclHigh()
{
  release(kScl);
  if (level(kScl) || gStuck) return;
  uint64_t deadline;
  clock_interval_to_deadline(kStretchUs, kMicrosecondScale, &deadline);
  while (!level(kScl) && mach_absolute_time() < deadline) spinUs(1);
  if (!level(kScl)) gStuck = true;
}

void start()
{
  release(kSda);
  sclHigh();
  half();
  low(kSda);
  half();
  low(kScl);
  half();
}

void stop()
{
  low(kSda);
  half();
  sclHigh();
  half();
  release(kSda);
  half();
}

bool put(uint8_t byte)
{
  for (int i = 7; i >= 0; i--) {
    if (byte & (1U << i)) release(kSda);
    else low(kSda);
    half();
    sclHigh();
    half();
    low(kScl);
  }
  release(kSda);
  half();
  sclHigh();
  half();
  const bool ack = !level(kSda);
  low(kScl);
  half();
  return ack;
}

uint8_t get(bool ack)
{
  uint8_t byte = 0;
  release(kSda);
  for (int i = 0; i < 8; i++) {
    half();
    sclHigh();
    half();
    byte = uint8_t((byte << 1) | (level(kSda) ? 1 : 0));
    low(kScl);
  }
  if (ack) low(kSda);
  half();
  sclHigh();
  half();
  low(kScl);
  release(kSda);
  half();
  return byte;
}

// Lets a device holding SDA low mid-byte go (up to nine clocks, no START, so nothing is addressed), then a STOP
void busClear()
{
  gStuck = false;
  for (int i = 0; i < 9 && !level(kSda) && level(kScl); i++) {
    low(kScl);
    half();
    sclHigh();
    half();
  }
  low(kSda);
  half();
  sclHigh();
  half();
  release(kSda);
  half();
}

// A register read: the register number, a repeated START, then length bytes. 0 on success, else the step that failed (1 the address
// or register NAKed, 2 the read address NAKed, 3 SCL held low). The only bytes ever sent with W are the address and the register number.
int readOnce(uint8_t address, uint8_t reg, uint8_t *buffer, unsigned length)
{
  gStuck = false;
  start();
  if (!put(uint8_t(address << 1)) || !put(reg)) {
    stop();
    return 1;
  }
  start();
  if (!put(uint8_t((address << 1) | 1))) {
    stop();
    return 2;
  }
  for (unsigned i = 0; i < length; i++) buffer[i] = get(i + 1 < length);
  stop();
  return gStuck ? 3 : 0;
}

// The thread can be preempted mid-transfer; a chip that times the bus out then NAKs, so a failed read is tried twice more
unsigned gFails;
// One transfer at a time: this thread and the motor's (s9_max77705_motor below) share the bus
IOLock *gBus;
int readReg(uint8_t address, uint8_t reg, uint8_t *buffer, unsigned length)
{
  int r = 0;
  IOLockLock(gBus);
  for (int attempt = 0; attempt < 3; attempt++) {
    if (!(r = readOnce(address, reg, buffer, length))) break;
    gFails++;
    busClear();
    spinUs(200);
  }
  IOLockUnlock(gBus);
  return r;
}

int writeOnce(uint8_t address, uint8_t reg, const uint8_t *data, unsigned length)
{
  gStuck = false;
  start();
  bool ok = put(uint8_t(address << 1)) && put(reg);
  for (unsigned i = 0; ok && i < length; i++) ok = put(data[i]);
  stop();
  return !ok ? 1 : gStuck ? 3 : 0;
}

int writeReg(uint8_t address, uint8_t reg, const uint8_t *data, unsigned length)
{
  int r = 0;
  IOLockLock(gBus);
  for (int attempt = 0; attempt < 3; attempt++) {
    if (!(r = writeOnce(address, reg, data, length))) break;
    gFails++;
    busClear();
    spinUs(200);
  }
  IOLockUnlock(gBus);
  return r;
}

bool word(uint8_t reg, uint16_t *value)
{
  uint8_t b[2];
  if (readReg(kFg, reg, b, 2)) return false;
  *value = uint16_t(b[0] | b[1] << 8);
  return true;
}

bool byte(uint8_t address, uint8_t reg, uint8_t *value) { return readReg(address, reg, value, 1) == 0; }

struct Reading {
  bool ok;                                   // every register below read
  uint16_t repSoc, vfSoc, vcell, repCap, fullCapRep, designCap, tte, ttf, status;
  int16_t current, avgCurrent, temp;
  uint8_t intOk, dtls0, dtls1, dtls2, cnfg0;
  // Derived
  unsigned socTenths, vfTenths, mv;          // 0.1 %, mV
  int ma, avgMa, tempCenti;                  // mA (positive into the battery), 0.01 C
  bool external, charging, full;
};

bool readAll(Reading &r)
{
  uint16_t cur = 0, avg = 0, temp = 0;
  r.ok = word(0x06, &r.repSoc) && word(0xff, &r.vfSoc) && word(0x09, &r.vcell) && word(0x0a, &cur) && word(0x0b, &avg) &&
         word(0x08, &temp) && word(0x05, &r.repCap) && word(0x10, &r.fullCapRep) && word(0x18, &r.designCap) &&
         word(0x11, &r.tte) && word(0x20, &r.ttf) && word(0x00, &r.status) && byte(kChg, 0xb2, &r.intOk) &&
         byte(kChg, 0xb3, &r.dtls0) && byte(kChg, 0xb4, &r.dtls1) && byte(kChg, 0xb5, &r.dtls2) && byte(kChg, 0xb7, &r.cnfg0);
  if (!r.ok) return false;
  r.current = int16_t(cur);
  r.avgCurrent = int16_t(avg);
  r.temp = int16_t(temp);
  r.socTenths = (unsigned(r.repSoc) * 10 + 128) / 256;
  r.vfTenths = (unsigned(r.vfSoc) * 10 + 128) / 256;
  r.mv = unsigned(r.vcell) * 5 / 64;          // 78.125 uV
  r.ma = int(r.current) * 5 / 16;             // 312.5 uA
  r.avgMa = int(r.avgCurrent) * 5 / 16;
  r.tempCenti = int(r.temp) * 100 / 256;
  const unsigned chgin = (r.dtls0 >> 5) & 3, wcin = (r.dtls0 >> 3) & 3, chg = r.dtls1 & 0xf;
  const int cable = gCable;
  r.external = (cable >= 0 ? cable == 1 : (chgin == 3 || (r.intOk & 0x40))) || wcin == 3 || (r.intOk & 0x20);
  // Top-off (3) is the charger holding a full cell: iOS shows it as fully charged, not charging (use1: "charging" at 100 %)
  r.charging = r.external && chg <= 2;
  r.full = r.external && (chg == 3 || chg == 4 || (r.socTenths >= 995 && chg != 1 && chg != 2));
  return true;
}

// What gets published: a cell voltage and state of charge that a Li-ion cell can have, and that agree roughly (no 0 % at 3.9 V)
bool sane(const Reading &r)
{
  if (!r.ok || r.mv < 2800 || r.mv > 4600 || r.socTenths > 1020 || r.tempCenti < -2000 || r.tempCenti > 7000) return false;
  if (r.socTenths < 50 && r.mv > 3750) return false;
  if (r.socTenths > 950 && r.mv < 3600) return false;
  return true;
}

void fmtTenths(int v, char *out, size_t cap)
{
  const int a = v < 0 ? -v : v;
  snprintf(out, cap, "%s%d.%d", v < 0 ? "-" : "", a / 10, a % 10);
}

// The thermistors: the PM8998's ADC (SID 0, peripheral 0x31, Linux's qcom-spmi-adc5.c "rev2"), through the apps processor's own SPMI
// channel (v5 arbiter, as Sdm845Bluetooth.cpp). Ratiometric, 1024 decimation, settle step 2 as in the DT.
volatile uint32_t *gAdc;
volatile uint32_t *mapAt(uint64_t pa, uint64_t bytes, IOMemoryMap **map)
{
  IODeviceMemory *d = IODeviceMemory::withRange(pa, bytes);
  *map = d ? d->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
  OSSafeReleaseNULL(d);
  return *map ? reinterpret_cast<volatile uint32_t *>((*map)->getVirtualAddress()) : nullptr;
}

void adcOpen()
{
  IOMemoryMap *coreMap = nullptr, *cnfgMap = nullptr, *regsMap = nullptr;
  volatile uint32_t *core = mapAt(0x0c440000, 0x1100, &coreMap), *cnfg = mapAt(0x0c40a000, 0x26000, &cnfgMap);
  int apid = -1;
  for (unsigned i = 0; core && cnfg && i < 512 && apid < 0; i++) {
    const uint32_t v = core[(0x900 + 4 * i) / 4];
    if (((v >> 16) & 0xf) == 0 && ((v >> 8) & 0xff) == 0x31 && (cnfg[i] & 7) == 0) apid = int(i);
  }
  OSSafeReleaseNULL(cnfgMap);
  OSSafeReleaseNULL(coreMap);
  if (apid >= 0) gAdc = mapAt(0x0c600000ull + 0x10000ull * unsigned(apid), 0x1000, &regsMap);
  IOLog("s9chg: adc on spmi channel %d%s\n", apid, gAdc ? "" : ": no temperatures, so no charging");
}

int adcCommand(uint32_t command)
{
  put32(gAdc[0], command);
  uint32_t status = 0;
  for (unsigned i = 0; i < 2000 && !(status = gAdc[0x8 / 4]); i++) spinUs(1);
  return status == 1 ? 0 : -1;
}
int adcRead(unsigned off)
{
  put32(gAdc[0x4 / 4], 0);
  return adcCommand(1u << 27 | off << 4) ? -1 : int(gAdc[0x18 / 4] & 0xff);
}
bool adcWrite(unsigned off, uint8_t v)
{
  put32(gAdc[0x4 / 4], 0);
  put32(gAdc[0x10 / 4], v);
  return adcCommand(off << 4) == 0;
}

unsigned gAdcMisses;
int gAdcWhy;                                 // the last miss: 1 a write, 2 the status (its value above bit 8), 3 no end, 4 the data
int adcOnce(uint8_t channel)
{
  if (!adcWrite(0x42, 1 << 4 | 2 << 2) || !adcWrite(0x43, 0) || !adcWrite(0x44, channel) || !adcWrite(0x45, 2) || !adcWrite(0x46, 0x80) ||
      !adcWrite(0x47, 0x80)) { gAdcWhy = 1; return -1; }
  for (int i = 0; i < 100; i++) {
    IOSleep(1);
    const int s = adcRead(0x08);
    if (s < 0 || (s & 0x80)) { gAdcWhy = 2 | s << 8; return -1; }
    if ((s & 3) == 1) {
      const int lo = adcRead(0x50), hi = adcRead(0x51), v = lo | hi << 8;
      if (lo >= 0 && hi >= 0 && v < 0x8000) return v;
      gAdcWhy = 4 | v << 8;
      return -1;
    }
  }
  gAdcWhy = 3;
  return -1;
}

// About one reading in thirty missed without the second and third tries (uw47)
int adcCode(uint8_t channel)
{
  for (int i = 0; i < 3; i++) {
    const int v = adcOnce(channel);
    if (v >= 0) return v;
    gAdcMisses++;
    IOSleep(5);
  }
  return -1;
}

// The DT's tables: the code at 90, 85, ... -20 C (0.1 C steps of 50 between)
constexpr unsigned kSteps = 23;
constexpr uint16_t kBatTable[kSteps] = {0x4a4, 0x529, 0x5ef, 0x6d2, 0x7e1, 0x8f3, 0xb9e, 0xd8d, 0xfd6, 0x127f, 0x1557, 0x1880, 0x1be1, 0x1fe5,
                                        0x2358, 0x2734, 0x2aec, 0x2e0b, 0x30a5, 0x33f6, 0x3661, 0x385e, 0x39cf};
constexpr uint16_t kUsbTable[kSteps] = {0x4ab, 0x570, 0x63c, 0x73a, 0x861, 0x96e, 0xbaf, 0xda0, 0xfe3, 0x1284, 0x1554, 0x1872, 0x1bd5, 0x2018,
                                        0x2361, 0x273d, 0x2af8, 0x2e2f, 0x30fb, 0x341c, 0x3687, 0x387d, 0x39fd};
constexpr uint16_t kChgTable[kSteps] = {0x411, 0x4d1, 0x57f, 0x640, 0x727, 0x81e, 0xb7b, 0xd6d, 0xfb7, 0x1258, 0x1529, 0x1846, 0x1b5f, 0x1f79,
                                        0x22d4, 0x266e, 0x29d5, 0x2c7b, 0x2ea8, 0x31ee, 0x34d1, 0x3688, 0x3794};
constexpr int kNoTemp = -9999;

// 0.1 C, or kNoTemp: a failed read, or a code off the table's cold end (an open sensor). The hot end reads as 90 C, which stops charging.
int temperature(uint8_t channel, const uint16_t *table)
{
  if (!gAdc) return kNoTemp;
  int lo = 0xffff, hi = 0, sum = 0;
  for (int i = 0; i < 5; i++) {             // as Samsung's: five, without the lowest and the highest
    const int c = adcCode(channel);
    if (c < 0) return kNoTemp;
    lo = MIN(lo, c);
    hi = MAX(hi, c);
    sum += c;
  }
  const int code = (sum - lo - hi) / 3;
  if (code <= table[0]) return 900;
  for (unsigned i = 1; i < kSteps; i++)
    if (code <= table[i]) return 900 - 50 * int(i - 1) - 50 * (code - table[i - 1]) / (table[i] - table[i - 1]);
  return kNoTemp;
}

// The charger. Everything here runs on the reading thread.
int gMode = 2;                               // s9chg=, debug.s9chg
// debug.s9chg=3: the phone runs on its battery with the cable in (charger and buck off, Samsung's "buck off"), so the drain can be measured
// while the Mac reads the log. Ends by itself after three hours or at 30 %, with charging as usual.
bool gOnBattery;
uint64_t gOnBatterySince;
enum Source { kNone, kWaiting, kUsb500, kUsb1500, kTypeC3A, kWall5V, kFast9V };
constexpr struct { const char *name; int inputMa, chargeMa, mv; } kSources[] = {
  {"none", 500, 500, 5000}, {"finding out", 500, 500, 5000}, {"usb 500 mA", 500, 500, 5000}, {"usb 1.5 A", 1500, 1500, 5000},
  {"usb-c 3 A", 2100, 2100, 5000}, {"wall 5 V", 1800, 2100, 5000}, {"9 V", 1650, 2500, 9000}};
constexpr uint8_t kFloat4350 = 0x13, kFloat4150 = 0x03, kFloat4280 = 0x0c;
struct Charger {
  Source source;
  int inputMa;                               // what the source allows, when less than its row (a PD supply's own limit)
  uint8_t baseFloat;
  bool haveFloat, stoppedHot, stoppedCold, warm, cool, hotCharger, hotPort, timedOut, off;
  uint64_t pluggedAt, chargingSince;
  int bat, chg, usb;                         // 0.1 C
  int setInput, setCharge;
} gC;
// A charger that drops out within 15 s of being asked for 9 V, twice, isn't asked again until one has stayed in for a minute
unsigned gDrops;
bool gAsked;
bool askFor9V() { return gMode >= 2 && gDrops < 2; }

bool update(uint8_t reg, uint8_t mask, uint8_t value)
{
  uint8_t was;
  if (!byte(kChg, reg, &was)) return false;
  const uint8_t now = uint8_t((was & ~mask) | (value & mask));
  uint8_t check = 0;
  return now == was || (writeReg(kChg, reg, &now, 1) == 0 && byte(kChg, reg, &check) && (check & mask) == (value & mask));
}

// WDTCLR (CNFG_06 bits 1:0 = 01), written each time whatever it reads as; bits 3:2 = 11 keep the charger's settings writable
bool resetWatchdog()
{
  uint8_t v;
  if (!byte(kChg, 0xbd, &v)) return false;
  v = uint8_t((v & ~0x03) | 0x0c | 0x01);
  return writeReg(kChg, 0xbd, &v, 1) == 0;
}

// A command to the USB-C controller: the opcode and its data at 0x21, the end mark at 0x41, then its answer at 0x51 (the opcode first)
bool usbcCommand(uint8_t op, const uint8_t *data, unsigned n, uint8_t *answer, unsigned answerLength, unsigned waitMs)
{
  uint8_t out[8] = {op}, irq = 0;
  const uint8_t end = 0;
  for (unsigned i = 0; i < n && i < 7; i++) out[1 + i] = data[i];
  byte(kUsbc, 0x02, &irq);
  if (writeReg(kUsbc, 0x21, out, 1 + n) || writeReg(kUsbc, 0x41, &end, 1)) return false;
  for (unsigned t = 0; t < waitMs; t += 20) {
    IOSleep(20);
    if (byte(kUsbc, 0x02, &irq) && (irq & 0x80))
      return readReg(kUsbc, 0x51, answer, answerLength) == 0 && answer[0] == op;
  }
  IOLog("s9chg: usb-c controller: no answer to command %#x\n", op);
  return false;
}

void limits(int inputMa, int chargeMa)
{
  if (inputMa == gC.setInput && chargeMa == gC.setCharge) return;
  const uint8_t in = uint8_t(inputMa / 25 - 1), ch = uint8_t(chargeMa / 50);
  if (update(0xc0, 0x7f, in) && update(0xb9, 0x3f, ch)) {
    gC.setInput = inputMa;
    gC.setCharge = chargeMa;
    IOLog("s9chg: limits: %d mA in, %d mA to the battery\n", inputMa, chargeMa);
  } else {
    gC.setInput = gC.setCharge = 0;
    IOLog("s9chg: limits not written\n");
  }
}

// VBUS as the USB-C controller sees it, in its steps: 2 is 4.5-5.5 V, 6 is 8.5-9.5 V
unsigned vbusStep()
{
  uint8_t s = 0;
  return byte(kUsbc, 0x06, &s) ? s >> 4 : 0;
}

Source identify()
{
  uint8_t st[8] = {}, a[32] = {};
  if (readReg(kUsbc, 0x06, st, sizeof st)) return kUsb500;
  const unsigned type = st[2] & 3, special = (st[2] >> 3) & 7, rp = (st[4] >> 4) & 3;
  const bool contract = st[7] & 0x10;
  IOLog("s9chg: port: vbus step %u, bc1.2 type %u (special %u), type-c current %u, cc state %u, pd %s\n", st[0] >> 4, type, special, rp,
        st[4] & 7, contract ? "contract" : "none");
  gC.inputMa = 0;
  // USB PD: its supplies, and the best of them up to 9 V and Samsung's 15 W
  if (contract && usbcCommand(0x30, nullptr, 0, a, 32, 1000)) {
    const unsigned count = MIN(a[1] & 7u, 7u), current = (a[1] >> 3) & 7;
    unsigned best = 0;
    int bestMw = 0, bestMv = 0, bestMa = 0;
    for (unsigned i = 0; i < count; i++) {
      const uint8_t *q = a + 2 + 4 * i;
      const uint32_t pdo = q[0] | q[1] << 8 | q[2] << 16 | uint32_t(q[3]) << 24;
      if (pdo >> 30) continue;                // fixed supplies only
      const int ma = int(pdo & 0x3ff) * 10, mv = int((pdo >> 10) & 0x3ff) * 50;
      const int useMa = MIN(ma, mv > 5500 ? 1650 : 2100), mw = mv * useMa / 1000;
      IOLog("s9chg: pd supply %u: %d mV, %d mA%s\n", i + 1, mv, ma, i + 1 == current ? " (in use)" : "");
      if (mv >= 4500 && mv <= 9000 && (askFor9V() || mv <= 5500) && mw > bestMw) { best = i + 1; bestMw = mw; bestMv = mv; bestMa = useMa; }
    }
    if (best) {
      gC.inputMa = bestMa;
      if (best != current) {
        const uint8_t n = uint8_t(best);
        uint8_t r[4] = {};
        limits(500, 500);
        gAsked = bestMv > 5500;
        usbcCommand(0x32, &n, 1, r, 2, 1000);
        for (int t = 0; bestMv > 5500 && t < 30 && vbusStep() < 5; t++) IOSleep(100);
      }
      const unsigned step = vbusStep();
      IOLog("s9chg: pd supply %u asked for (%d mV); vbus step %u\n", best, bestMv, step);
      if (bestMv > 5500 && step >= 5) return kFast9V;
      if (bestMv > 5500) { gC.inputMa = 0; return kUsb1500; }
      return bestMa >= 2100 ? kTypeC3A : bestMa >= 1500 ? kUsb1500 : kUsb500;
    }
  }
  if (type == 3) {
    // A wall charger: Samsung's 9 V (AFC), and QC 2.0's where it doesn't answer to that
    if (askFor9V() && !contract && rp <= 1) {
      limits(500, 500);
      gAsked = true;
      uint8_t want = 0x46, qc = 0x09;
      for (int attempt = 0; attempt < 3; attempt++) {
        if (!usbcCommand(0x21, &want, 1, a, 11, 3000)) { IOLog("s9chg: afc: no answer\n"); break; }
        IOLog("s9chg: afc: result %u, vbus step %u\n", a[1], a[2]);
        if (a[1] == 0 && (a[2] == 5 || a[2] == 6)) return kFast9V;
        if (a[1] == 4) {
          if (usbcCommand(0x22, &qc, 1, a, 3, 3000)) IOLog("s9chg: qc: result %u, vbus step %u\n", a[1], a[2]);
          if (a[0] == 0x22 && a[1] == 0 && (a[2] == 5 || a[2] == 6)) return kFast9V;
          break;
        }
        if (a[1] == 5) {                      // it lists what it can do: its own 9 V byte
          uint8_t other = 0;
          for (int i = 3; i <= 10 && a[i] && !other; i++) if ((a[i] & 0xf0) == 0x40) other = a[i];
          if (!other || other == want) break;
          want = other;
          continue;
        }
        if (a[1] < 6 || (a[1] > 7 && a[1] < 16)) break;
      }
      if (vbusStep() > 3) return kFast9V;
    }
    return kWall5V;
  }
  if (rp == 3) return kTypeC3A;
  if (rp == 2 || type == 2) return kUsb1500;
  return kUsb500;
}

void below(bool &state, int value, int enter, int leave) { state = state ? value < leave : value <= enter; }
void above(bool &state, int value, int enter, int leave) { state = state ? value > leave : value >= enter; }

// One pass, after a reading and before the next. now in seconds
void charge(const Reading &r, uint64_t now)
{
  static Charger last;
  gC.bat = temperature(0x54, kBatTable);
  // The charger's and port's keep their last value over a miss; the battery's must be fresh
  const int chg = temperature(0x50, kChgTable), usb = temperature(0x56, kUsbTable);
  if (chg != kNoTemp || !gC.haveFloat) gC.chg = chg;
  if (usb != kNoTemp || !gC.haveFloat) gC.usb = usb;
  if (gMode <= 0) return;
  if (gC.bat != kNoTemp && gC.bat >= 0) {
    const uint8_t t[2] = {uint8_t((gC.bat % 10) * 1000 / 39), uint8_t(gC.bat / 10)};
    writeReg(kFg, 0x08, t, 2);
  }
  if (!gC.haveFloat) {
    uint8_t f = 0;
    if (!byte(kChg, 0xbb, &f)) return;
    f &= 0x3f;
    gC.baseFloat = f >= kFloat4280 && f <= kFloat4350 ? f : kFloat4350;
    if (!update(0xbd, 0x0c, 0x0c)) return;     // the settings' write protection, off as Samsung's driver leaves it
    gC.haveFloat = true;
    IOLog("s9chg: float code as left %#x, using %#x\n", f, gC.baseFloat);
  }
  if (!r.external) {
    if (gC.source != kNone) {
      if (gAsked && now < gC.pluggedAt + 15) IOLog("s9chg: dropped out after being asked for 9 V (%u)\n", ++gDrops);
      gAsked = false;
      gC = {kNone, 0, gC.baseFloat, true, false, false, gC.warm, gC.cool, false, false, false, gC.off, 0, 0, gC.bat, gC.chg, gC.usb, 0, 0};
      IOLog("s9chg: unplugged\n");
    }
    limits(500, 500);                         // what the next charger starts from
    return;
  }
  if (gC.source == kNone) {
    gC.source = kWaiting;
    gC.pluggedAt = now;
    limits(500, 500);
  }
  if (now > gC.pluggedAt + 60) gDrops = gAsked = 0;
  if (gC.source == kWaiting && now >= gC.pluggedAt + 2) {
    gC.source = identify();
    IOLog("s9chg: source: %s\n", kSources[gC.source].name);
  }

  // Samsung's limits for this battery (0.1 C): stop at 50 (again below 45) and at 0 (again above 5); less current and 4.15 V from 41
  // (until 39) and below 15 (until 20); less from a warm charger (49, until 47). The port's are ours: less at 60, stop at 70.
  if (gC.bat == kNoTemp) {
    IOLog("s9chg: no battery temperature: the watchdog isn't reset, and charging stops within 80 s\n");
    return;
  }
  if (gMode == 3 && gOnBattery && (now > gOnBatterySince + 10800 || r.socTenths < 300)) gMode = 2;
  if (gMode == 3 || gOnBattery) {
    if (gMode == 3 && !gOnBattery) gOnBatterySince = now;
    const bool on = gMode == 3, ok = update(0xb7, 0x0f, on ? 0x00 : 0x05);
    if (on != gOnBattery || !ok) IOLog("s9chg: running on the battery %s%s\n", on ? "with the cable in" : "ended, charging as usual", ok ? "" : " (the write failed)");
    if (ok) gOnBattery = on;
    resetWatchdog();
    if (on) return;
  }
  above(gC.stoppedHot, MAX(gC.bat, gC.usb - 200), 500, 450);
  below(gC.stoppedCold, gC.bat, 0, 50);
  above(gC.warm, gC.bat, 410, 390);
  below(gC.cool, gC.bat, 150, 200);
  above(gC.hotCharger, gC.chg, 490, 470);
  above(gC.hotPort, gC.usb, 600, 550);
  if (gC.chargingSince == 0) gC.chargingSince = now;
  if (r.full) gC.chargingSince = now;
  gC.timedOut = now - gC.chargingSince > 36000;    // Samsung's longest: 10 h without getting full

  int in = kSources[gC.source].inputMa, ch = kSources[gC.source].chargeMa;
  if (gC.inputMa) in = MIN(in, gC.inputMa);
  if (gC.warm) ch = MIN(ch, 1250);
  if (gC.cool) ch = MIN(ch, 800);
  if (gC.hotCharger) { in = MIN(in, 1000); ch = MIN(ch, 1500); }
  if (gC.hotPort) { in = MIN(in, 500); ch = MIN(ch, 500); }
  limits(in, ch);
  const uint8_t wanted = gC.warm || gC.cool ? kFloat4150 : gC.baseFloat;
  const bool stop = gC.stoppedHot || gC.stoppedCold || gC.timedOut;
  const uint8_t state = r.dtls1 & 0xf;
  // Off and on again: a watchdog that had expired, or a full battery that has run down below Samsung's 4.28 V
  const bool again = !stop && (state == 0xb || (state == 4 && r.mv < (wanted == kFloat4150 ? 4000 : 4280)) || (gC.off && !stop));
  bool ok = update(0xbb, 0x3f, wanted);
  if (stop || again || !ok) ok = update(0xb7, 0x01, 0) && ok;
  ok = resetWatchdog() && ok;
  if (again && ok) {
    IOSleep(20);
    ok = update(0xb7, 0x01, 0x01);
    IOLog("s9chg: charging turned on (was state %x)\n", state);
  }
  if (stop != gC.off || !ok) IOLog("s9chg: charging %s%s%s%s%s\n", stop ? "stopped:" : "allowed", gC.stoppedHot ? " too warm" : "",
                                    gC.stoppedCold ? " too cold" : "", gC.timedOut ? " 10 h without getting full" : "", ok ? "" : " (a write failed)");
  gC.off = stop;
  if (gC.warm != last.warm || gC.cool != last.cool || gC.hotCharger != last.hotCharger || gC.hotPort != last.hotPort)
    IOLog("s9chg: warm %d, cool %d, charger warm %d, port warm %d\n", gC.warm, gC.cool, gC.hotCharger, gC.hotPort);
  last = gC;
}

int s9chgSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  int v = gMode;
  const int e = SYSCTL_OUT(req, &v, sizeof v);
  if (e || !req->newptr) return e;
  if (req->newlen != sizeof v) return EINVAL;
  const int in = SYSCTL_IN(req, &v, sizeof v);
  if (in) return in;
  if (v < 0 || v > 3) return EINVAL;
  gMode = v;
  return 0;
}
}  // namespace
SYSCTL_DECL(_debug);
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9chg, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9chgSysctl, "I",
                  "charging: 0 read only, 1 at 5 V, 2 asks for 9 V, 3 runs on the battery");

class Sdm845Battery : public IOPMPowerSource {
  OSDeclareDefaultStructors(Sdm845Battery)
  bool published = false;

  void number(const char *key, int64_t value)
  {
    const OSSymbol *symbol = OSSymbol::withCString(key);
    OSNumber *n = OSNumber::withNumber((unsigned long long) value, 32);
    if (symbol && n) setPSProperty(symbol, n);
    OSSafeReleaseNULL(n);
    OSSafeReleaseNULL(symbol);
  }
  void flag(const char *key, bool value)
  {
    const OSSymbol *symbol = OSSymbol::withCString(key);
    if (symbol) setPSProperty(symbol, value ? kOSBooleanTrue : kOSBooleanFalse);
    OSSafeReleaseNULL(symbol);
  }

public:
  // Returns true the first time (when it registers the service)
  bool publish(const Reading &r)
  {
    const unsigned percent = r.socTenths >= 1000 ? 100 : (r.socTenths + 5) / 10;
    setBatteryInstalled(true);
    setExternalConnected(r.external);
    setExternalChargeCapable(r.external);
    setIsCharging(r.charging);
    setAtCriticalLevel(false);
    setCurrentCapacity(percent);
    setMaxCapacity(100);
    setVoltage(r.mv);
    setAmperage(r.avgMa);
    // TTE/TTF are in 5.625 s; 0xffff is none (iOS: 0xffff, still calculating)
    const uint16_t t = r.charging ? r.ttf : r.tte;
    setTimeRemaining(t == 0xffff ? 0xffff : unsigned(t) * 5625 / 60000);
    flag("FullyCharged", r.full);
    // powerd's "Raw External Connected" (and from it "Show Charging UI", the bolt) comes from this key, not ExternalConnected:
    // keys1 had "AC Power" with "Raw External Connected": false, and no bolt with the cable in or out
    flag("AppleRawExternalConnected", r.external);
    number("InstantAmperage", r.ma);
    number("Temperature", r.tempCenti);
    number("AppleRawCurrentCapacity", r.repCap);
    number("AppleRawMaxCapacity", r.fullCapRep);
    number("NominalChargeCapacity", r.fullCapRep);
    number("DesignCapacity", r.designCap);
    OSDictionary *adapter = OSDictionary::withCapacity(1);
    if (adapter) {
      // USB family: host 0xe0004000 when VBUS is there (what the charger's details can tell; a dedicated port reads the same),
      // 0 for none
      OSNumber *family = OSNumber::withNumber(r.external ? 0xe0004000ULL : 0ULL, 32);
      if (family) { adapter->setObject(kIOPMPSAdapterDetailsFamilyKey, family); family->release(); }
      if (r.external && gC.source > kWaiting) {
        const int ma = gC.inputMa ? MIN(gC.inputMa, kSources[gC.source].inputMa) : kSources[gC.source].inputMa, mv = kSources[gC.source].mv;
        const struct { const char *key; int value; } facts[] = {{"Watts", (ma * mv + 500000) / 1000000}, {"Current", ma}, {"AdapterVoltage", mv}};
        for (const auto &f : facts) {
          OSNumber *n = OSNumber::withNumber((unsigned long long) f.value, 32);
          if (n) { adapter->setObject(f.key, n); n->release(); }
        }
      }
      const OSSymbol *key = OSSymbol::withCString(kIOPMPSAdapterDetailsKey);
      if (key) setPSProperty(key, adapter);
      OSSafeReleaseNULL(key);
      adapter->release();
    }
    bool first = false;
    if (!published) {
      // The properties are in place before anyone finds the service
      published = true;
      first = true;
      registerService();
    }
    updateStatus();
    return first;
  }
};
OSDefineMetaClassAndStructors(Sdm845Battery, IOPMPowerSource)

namespace {
void battThread(void *, wait_result_t)
{
  int mode = 2;
  PE_parse_boot_argn("s9batt", &mode, sizeof mode);
  IODeviceMemory *d = IODeviceMemory::withRange(kPinsBase, kPinsSize);
  gPinsMap = d ? d->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
  OSSafeReleaseNULL(d);
  if (!gPinsMap) {
    IOLog("s9batt: no pin mapping\n");
    return;
  }
  gPins = reinterpret_cast<volatile uint32_t *>(gPinsMap->getVirtualAddress());
  for (unsigned pin = kSda; pin <= kScl; pin++) {
    const uint32_t c = cfg(pin), v = io(pin);
    IOLog("s9batt: pin %u as left: cfg %x (func %u, pull %u, drive %u mA, oe %u) io %x (in %u)\n", pin, c, (c >> 2) & 15, c & 3,
          2 * (((c >> 6) & 7) + 1), (c >> 9) & 1, v, v & kIoIn);
  }
  // GPIOs, output value 0 (driven only while OE is set), with their pull-ups; they stay so for the rest of the run
  for (unsigned pin = kSda; pin <= kScl; pin++) {
    put32(io(pin), io(pin) & ~kIoOut);
    put32(cfg(pin), (cfg(pin) & ~(kCfgPull | kCfgFunc | kCfgDrive | kCfgOe)) | kCfgPullUp);
  }
  spinUs(100);
  const bool sdaHigh = level(kSda), sclUp = level(kScl);
  busClear();
  uint8_t id = 0, rev = 0;
  uint16_t devName = 0;
  const bool idOk = byte(kPmic, 0x00, &id) && byte(kPmic, 0x01, &rev), nameOk = word(0x21, &devName);
  IOLog("s9batt: bus idle sda %u scl %u; pmic id %s%x rev %x, fg devname %s%x, %u retries; %s\n", sdaHigh, sclUp, idOk ? "" : "(failed) ",
        id, rev, nameOk ? "" : "(failed) ", devName, gFails, mode >= 2 ? "publishing an IOPMPowerSource" : "logging only (s9batt=1)");

  Sdm845Battery *battery = nullptr;
  if (mode >= 2) {
    battery = OSTypeAlloc(Sdm845Battery);
    if (!battery || !battery->init() || !battery->attach(IOService::getPlatform())) {
      IOLog("s9batt: no power source\n");
      OSSafeReleaseNULL(battery);
    }
  }

  PE_parse_boot_argn("s9chg", &gMode, sizeof gMode);
  sysctl_register_oid(&sysctl__debug_s9chg);
  adcOpen();
  const uint64_t begin = mach_absolute_time();
  Source lastSource = kNone;
  unsigned n = 0, lastPercent = ~0U, readFails = 0, insane = 0;
  bool lastExternal = false, lastCharging = false;
  for (;; n++) {
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time() - begin, &ns);
    const uint64_t s = ns / 1000000000ULL;
    Reading r = {};
    const unsigned failsBefore = gFails;
    if (!readAll(r)) {
      readFails++;
      IOLog("s9batt: %llu s: read failed (%u retries; %u failed readings, %u not sane)\n", s, gFails - failsBefore, readFails, insane);
      busClear();
    } else {
      char soc[12], vf[12], temp[12];
      fmtTenths(int(r.socTenths), soc, sizeof soc);
      fmtTenths(int(r.vfTenths), vf, sizeof vf);
      fmtTenths(r.tempCenti / 10, temp, sizeof temp);
      const bool ok = sane(r);
      IOLog("s9batt: %llu s: %s %% (vf %s), %u mV, %d mA (avg %d), %s C, %u/%u mAh (design %u), tte %x ttf %x, status %x; "
            "chg ok %x dtls %x/%x/%x cnfg0 %x: %s%s%s%s, %u retries\n",
            s, soc, vf, r.mv, r.ma, r.avgMa, temp, r.repCap, r.fullCapRep, r.designCap, r.tte, r.ttf, r.status, r.intOk, r.dtls0,
            r.dtls1, r.dtls2, r.cnfg0, r.external ? "external" : "battery", r.charging ? ", charging" : "", r.full ? ", full" : "",
            ok ? "" : ", NOT SANE (not published)", gFails - failsBefore);
      charge(r, s);
      char bat[12], chg[12], usb[12];
      fmtTenths(gC.bat, bat, sizeof bat);
      fmtTenths(gC.chg, chg, sizeof chg);
      fmtTenths(gC.usb, usb, sizeof usb);
      IOLog("s9chg: %llu s: battery %s C, charger %s C, port %s C; %s, %d mA in, %d mA out at most%s; adc misses %u (%#x)\n", s, bat, chg, usb,
            kSources[gC.source].name, gC.setInput, gC.setCharge, gMode <= 0 ? " (read only)" : gC.off ? ", stopped" : "", gAdcMisses, gAdcWhy);
      if (gC.bat != kNoTemp) r.tempCenti = gC.bat * 10;
      if (!ok) insane++;
      if (battery && ok) {
        const unsigned percent = r.socTenths >= 1000 ? 100 : (r.socTenths + 5) / 10;
        if (percent != lastPercent || r.external != lastExternal || gC.source != lastSource || r.charging != lastCharging || n % kPublishEvery == 0) {
          if (battery->publish(r)) IOLog("s9batt: %llu s: IOPMPowerSource registered at %u %%\n", s, percent);
          lastPercent = percent;
          lastExternal = r.external;
          lastSource = gC.source;
          lastCharging = r.charging;
        }
      }
    }
    // The next reading in kPeriodMs, or at once when the cable changes
    const uint32_t seq = gCableSeq;
    const unsigned period = gC.source == kWaiting ? 1000 : gOnBattery ? 5000 : kPeriodMs;
    const int mode0 = gMode;
    const unsigned nap = s9Dark(kDarkPolls) ? 500 : 100;
    for (unsigned slept = 0; slept < period && gCableSeq == seq && gMode == mode0; slept += nap) IOSleep(nap);
    if (gCableSeq != seq) IOLog("s9batt: cable %s: reading now\n", gCable == 1 ? "in" : "out");
  }
}
}  // namespace

extern "C" void native_s9_battery_cable(int present)
{
  gCable = present ? 1 : 0;
  gCableSeq = gCableSeq + 1;
}

extern "C" void native_s9_batt_start(void)
{
  int mode = 2;
  if (PE_parse_boot_argn("s9batt", &mode, sizeof mode) && mode <= 0) {
    IOLog("s9batt: off (s9batt=%d)\n", mode);
    return;
  }
  if (!(gBus = IOLockAlloc())) return;
  thread_t thread = nullptr;
  if (kernel_thread_start(battThread, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
}

// The vibration motor's stage (Sdm845Motor.cpp) in the same chip, on the same bus: its bias and its resonant-motor, enable and divide-by-128 bits, and no
// other bit or register. Each write is read back. 0 done; the battery's thread must have mapped the pins first.
extern "C" int s9_max77705_motor(int on)
{
  constexpr uint8_t kMain1 = 0x02, kBias = 0x80, kMconfig = 0x10, kLra = 0x80, kEnable = 0x40, kDiv128 = 0x02;
  if (!gBus || !gPins) return -1;
  uint8_t v = 0, seen = 0;
  if (on) {
    if (!byte(kPmic, kMain1, &v)) return -2;
    if (!(v & kBias)) {
      v |= kBias;
      if (writeReg(kPmic, kMain1, &v, 1) || !byte(kPmic, kMain1, &seen) || seen != v) return -3;
    }
  }
  if (!byte(kPmic, kMconfig, &v)) return -4;
  const uint8_t want = uint8_t(on ? v | kLra | kEnable | kDiv128 : v & ~(kLra | kEnable));
  if (want == v) return 0;
  return writeReg(kPmic, kMconfig, &want, 1) || !byte(kPmic, kMconfig, &seen) || seen != want ? -5 : 0;
}
