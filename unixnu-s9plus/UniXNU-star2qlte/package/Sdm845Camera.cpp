// SPDX-License-Identifier: BSD-2-Clause-Patent
// The cameras of the S9+ (s9cam=<stage>, off by default). HANDOFF-ios27-usable.md, "Cameras".
//
// - s9cam=1: power the camera block and each camera (front: Sony IMX320; main rear: Sony IMX345), read the sensors' IDs over the camera's
//   own control bus (CCI), and switch everything off again. The IDs say the supplies, the clocks, the resets and the buses all work.
// - s9cam=3 (or 2): video, and sysctl debug.s9cam to hand it out (package/s9tools/s9camera.h: one entitled program only). First a test: five
//   seconds of each sensor's own colour bars, logged as numbers. Then the cameras stay off until that program asks.
// - s9cam=4: the same without the test.
//
// The way of a picture: sensor -> CSIPHY 2 (front) or 0 (rear) -> CSID 0 -> the raw path of IFE 0 (RDI 0, write master 0) -> memory.
//
// Order and values are Lineage's on this phone (2026-12-23: its live device tree, the vendor's com.qti.sensormodule.1_imx320.bin, and a
// trace of the regulators, pins and I2C writes while its camera app opened the front camera):
//   reset (TLMM 12) low; S2MPB02 LDO13 2.8 V (analogue), LDO6 1.8 V (I/O), LDO5 1.05 V (digital), about 4 ms apart; reset high;
//   titan_top_gdsc; MCLK2 on TLMM 15; 8 ms; CCI master 1 (TLMM 19 data, 20 clock), address 0x10, register 0x0016.
// The rear one, in kRear below: six supplies of a second power chip (S2MPB03, 0x56 on TLMM 11 and 74), reset TLMM 25, MCLK0 on TLMM 13,
// CCI master 0, address 0x1a. Its lens motor (AK7374, 0x0c on TLMM 89 and 90, Lineage's i2c@890000) has two supplies of the S2MPB02, LDO14 3.3 V
// and LDO10 1.8 V; it takes a 9-bit position. The front one has a motor too (AK7372, 0x0c on TLMM 93 and 94, Lineage's i2c@89c000, LDO16 2.8 V).
// The S2MPB02 is a small power chip at 0x59 on an I2C bus made of two plain pins (TLMM 23 data, 24 clock; i2c-gpio in Lineage). Its LDO n
// is register 0x1d + n: bit 7 on, bits 6:0 the voltage.
//
// Clock offsets: mainline camcc-sdm845.c and gcc-sdm845.c; the CCI's: i2c-qcom-cci.c; pins: pinctrl-sdm845.c.
// Nothing behind the camera's power domain is read before that domain and its bus clocks report on: a read there with them off hangs
// the core.
#include <IOKit/IOLib.h>
#include <IOKit/IOBSD.h>
#include <sys/sysctl.h>
#include <sys/errno.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <IOKit/IORegistryEntry.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <pexpert/pexpert.h>

extern "C" void native_s9_cam_start(void);

// The sensors' register lists, from the phone's own vendor files (experiments/camera/sensormodule.py; build-sdm845-ufs-probe.py passes the
// paths). Without them only stage 1 is built.
#ifdef S9_CAMERA_TABLES
#include S9_IMX320_TABLES
#include S9_IMX345_TABLES
#ifdef S9_S5K3M3_TABLES
#include S9_S5K3M3_TABLES
#endif
#else
struct s9cam_reg { unsigned short reg, value; unsigned char bytes; unsigned short delay_us; };
#endif

extern "C" { volatile uint32_t native_s9_camera_on; }   // a sensor streams (2: for a video that is being recorded, 3: iOS is changing Camera's mode): Sdm845Thermal's and Sdm845GpuProbe's limits (s9camlimit)

namespace {

constexpr uint64_t kGcc = 0x00100000, kCamcc = 0x0ad00000, kCci = 0x0ac4a000, kTlmm = 0x0350b000;   // TLMM from pin 11 (east tile) to pin 94 (south tile)
constexpr unsigned kCciPins[] = {17, 18, 19, 20};   // master 0's data and clock, master 1's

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
Map gGcc, gCam, gBus, gPin;
#ifdef S9_CAMERA_TABLES
Map gPhys, gPhy, gCsid, gIfe, gSmmu;
#endif
int gStage;

void spinUs(uint32_t us)
{
  uint64_t deadline;
  clock_interval_to_deadline(us, kMicrosecondScale, &deadline);
  while (mach_absolute_time() < deadline) __asm__ volatile("yield");
}

// ---- TLMM: CFG +0 (pull 1:0, function 5:2, drive 8:6, output enable 9), IN_OUT +4 (in 0, out 1)
uint32_t at(unsigned pin) { return ((pin >= 12 && pin <= 26) || (pin >= 89 && pin <= 96) ? 0x800000u : 0u) + 0x1000 * pin - 0xb000; }
void pinOut(unsigned pin, bool high)
{
  gPin.wr(at(pin) + 4, high ? 2 : 0);
  gPin.wr(at(pin), 1u << 9);
}
void pinFunc(unsigned pin, uint32_t function, uint32_t pull, uint32_t drive) { gPin.wr(at(pin), drive << 6 | function << 2 | pull); }

// ---- the power chips' buses: open drain, the output held at 0 and its enable switched
bool gStuck;
struct Chip { unsigned sda, scl; uint8_t address; };
constexpr Chip kMain = {23, 24, 0x59}, kSecond = {11, 74, 0x56}, kMotor = {89, 90, 0x0c}, kFrontMotor = {93, 94, 0x0c}, kTeleMotor = {93, 94, 0x0f}, kIris = {89, 90, 0x4c},   // S2MPB02, S2MPB03, the lens, its aperture
               kSteady = {89, 90, 0x24}, kExpander = {123, 124, 0x22};   // its stabiliser; the PCAL6524 with that one's reset
unsigned gSda, gScl;
uint8_t gChip;
void use(const Chip &c)
{
  gSda = c.sda;
  gScl = c.scl;
  gChip = c.address;
}
bool level(unsigned pin) { return gPin.rd(at(pin) + 4) & 1; }
void low(unsigned pin) { gPin.set(at(pin), 1u << 9); }
void release(unsigned pin) { gPin.clr(at(pin), 1u << 9); }
void half() { spinUs(5); }
void sclHigh()
{
  release(gScl);
  for (int i = 0; i < 2000 && !level(gScl); i++) spinUs(1);
  if (!level(gScl)) gStuck = true;
}
void start()
{
  release(gSda);
  sclHigh();
  half();
  low(gSda);
  half();
  low(gScl);
  half();
}
void stop()
{
  low(gSda);
  half();
  sclHigh();
  half();
  release(gSda);
  half();
}
bool put(uint8_t byte)
{
  for (int i = 7; i >= 0; i--) {
    if (byte & (1u << i)) release(gSda);
    else low(gSda);
    half();
    sclHigh();
    half();
    low(gScl);
  }
  release(gSda);
  half();
  sclHigh();
  half();
  const bool ack = !level(gSda);
  low(gScl);
  half();
  return ack;
}
uint8_t get(bool ack = false)
{
  uint8_t byte = 0;
  release(gSda);
  for (int i = 0; i < 9; i++) {   // the ninth clock: ACK for more, NAK to end
    if (i == 8 && ack) low(gSda);
    half();
    sclHigh();
    half();
    if (i < 8) byte = uint8_t(byte << 1 | (level(gSda) ? 1 : 0));
    low(gScl);
  }
  release(gSda);
  half();
  return byte;
}
int pmicRead(uint8_t reg)
{
  for (int attempt = 0; attempt < 3; attempt++) {
    gStuck = false;
    start();
    bool ok = put(uint8_t(gChip << 1)) && put(reg);
    uint8_t value = 0;
    if (ok) {
      start();
      ok = put(uint8_t(gChip << 1 | 1));
      if (ok) value = get();
    }
    stop();
    if (ok && !gStuck) return value;
  }
  return -1;
}
bool pmicWrite(uint8_t reg, uint8_t value)
{
  for (int attempt = 0; attempt < 3; attempt++) {
    gStuck = false;
    start();
    const bool ok = put(uint8_t(gChip << 1)) && put(reg) && put(value);
    stop();
    if (ok && !gStuck && pmicRead(reg) == value) return true;
  }
  return false;
}
bool chipSend(const uint8_t *data, unsigned count)   // a register and its bytes, not read back
{
  for (int attempt = 0; attempt < 3; attempt++) {
    gStuck = false;
    start();
    bool ok = put(uint8_t(gChip << 1));
    for (unsigned i = 0; ok && i < count; i++) ok = put(data[i]);
    stop();
    if (ok && !gStuck) return true;
  }
  return false;
}
struct Rail { const char *name; uint8_t reg, value; };

// ---- what differs from camera to camera
struct Table { const s9cam_reg *list; size_t count; };
struct Sensor {
  const char *name;
  uint32_t id;
  uint8_t address;
  unsigned master;                                 // of the CCI
  unsigned reset, mclk;                            // pins
  uint32_t mclkRcg, mclkCbcr;
  const Chip *chip;                                // its supplies, in power-up order
  Rail rails[6];
  unsigned railCount;
  uint32_t phy, phyCbcr, timerRcg, timerCbcr;      // its CSIPHY: number and clocks
  uint32_t lanes, phyLanes, csidLanes;
  uint32_t width, height, frameLines, margin;      // of the mode below; the longest exposure is frameLines - margin
  Table start, mode, streamOn, streamOff, holdOn, holdOff;
  const struct Motor *lens;                        // its focus motor
  bool twoExposures;                               // its mode is an HDR one (0x0220 = 0x61), where half the pixels take their exposure from 0x0224: the
                                                   // same as the others', as Lineage does. Left at the list's 161 lines they were almost black (to cam51)
  uint16_t idRegister = 0x0016;
  bool samsung = false;                            // 16-bit registers, and a gain of 32 for 1x where Sony's is 1024 - 1024 / x
  uint8_t expanderReset = 0;                       // the reset is this bit of the pin expander's port 1, not a pin of the SoC's
};
// A focus motor: a 9-bit position, sent as 00 hh ll with the bits at the top. Lineage's order for both: 00 00, 00 and `ready`, 02 00 (active), then
// positions. Rear: 145 to 240 in the dark, resting at 172. Front (camdbg.txt): 269 first, then 294, 320, 269; its region in the vendor's file is all
// 511. `park` is what `ready` stands for, where the springs hold the lens without power: it is taken there before the power goes, or it knocks.
struct Motor {
  Chip bus;
  Rail rails[2];
  unsigned railCount;
  uint8_t ready;
  uint32_t rest, park, low;
  bool rear;                                       // the aperture and the stabiliser are on its bus
};
constexpr Motor kRearLens = {kMotor, {{"ldo14", 0x2b, 0x6c}, {"ldo10", 0x27, 0x30}}, 2, 0x2c, 172, 88, 88, true},
                kFrontLens = {kFrontMotor, {{"ldo16", 0x2d, 0x58}}, 1, 0x90, 269, 288, 88, false},
                // the telephoto's (ak7374_t): where Lineage takes it is not known, so from the middle
                kTeleLens = {kTeleMotor, {{"ldo12", 0x29, 0x58}}, 1, 0x80, 256, 256, 40, false};
#ifdef S9_CAMERA_TABLES
#define LIST(name) {name, sizeof name / sizeof name[0]}
#define LISTS(sensor, mode) LIST(sensor##_start), LIST(sensor##_##mode), LIST(sensor##_stream_on), LIST(sensor##_stream_off), LIST(sensor##_hold_on), LIST(sensor##_hold_off)
#else
#define LISTS(sensor, mode) {}, {}, {}, {}, {}, {}
#endif
const Sensor kFront = {"front", 0x320, 0x10, 1, 12, 15, 0x4044, 0x405c, &kMain, {{"ldo13", 0x2a, 0x58}, {"ldo6", 0x23, 0x30}, {"ldo5", 0x22, 0x24}}, 3,
                       2, 0x5068, 0x504c, 0x5064, 2, 0x05, 0x10, 2640, 1980, 0x0a22, 20, LISTS(cam_imx320, mode0_2640x1980), &kFrontLens, true};
const Sensor kRear = {"rear", 0x345, 0x1a, 0, 25, 13, 0x4004, 0x401c, &kSecond,
                      {{"ldo3", 0x05, 0x2c}, {"ldo1", 0x03, 0x18}, {"ldo6", 0x08, 0x2a}, {"ldo2", 0x04, 0x20}, {"ldo5", 0x07, 0x38}, {"ldo4", 0x06, 0x20}}, 6,
                      0, 0x5020, 0x5004, 0x501c, 4, 0x55, 0x3210, 2016, 1512, 19104, 32, LISTS(cam_imx345, mode5_2016x1512), &kRearLens, false};
// The telephoto, S5K3M3: camera 2 for s9cam, and a test on request (debug.s9tele). It shares MCLK0 with the rear one and LDO6 with the front one. It may be on beside the
// rear one (gBeside), never beside the front one. LDO3 is a 12.5 mV step one: 0x20 is 1.0 V, read from the chip under Lineage.
#ifdef S9_S5K3M3_TABLES
#define TELE_LISTS LISTS(cam_s5k3m3, mode4_2016x1512)
#else
#define TELE_LISTS {}, {}, {}, {}, {}, {}
#endif
const Sensor kTele = {"telephoto", 0x30d3, 0x2d, 1, 13, 13, 0x4004, 0x401c, &kMain,
                      {{"ldo11", 0x28, 0x58}, {"ldo7", 0x24, 0x30}, {"ldo3", 0x20, 0x20}, {"ldo6", 0x23, 0x30}}, 4,
                      1, 0x5044, 0x5028, 0x5040, 4, 0x55, 0x3210, 2016, 1512, 0x0665, 28, TELE_LISTS, &kTeleLens, false, 0x0000, true, 0x20};
int gAskTele;                                      // under gLock: 1 its ID, 2 also five seconds of its colour bars, as numbers
#ifdef S9_S5K3M3_TABLES
const Sensor *const kSensors[] = {&kFront, &kRear, &kTele};
#else
const Sensor *const kSensors[] = {&kFront, &kRear};
#endif
uint32_t numberOf(const Sensor *sensor) { return sensor == &kFront ? 0 : sensor == &kRear ? 1 : 2; }   // s9camera.h's camera
const Sensor *gUse = &kFront;                      // the one in use: one at a time

// The converters that feed the low-voltage LDOs: Lineage's driver keeps all three on, the firmware leaves them off, and an LDO without its
// converter reads "on" and delivers nothing (cam1-cam5: the sensor never answered). Output first, then the enable bit, as Lineage has them.
struct Converter { const char *name; uint8_t control, on, output, value; };
const Converter kConverters[] = {{"buck1", 0x0b, 0xd8, 0x0c, 0x90}, {"buck2", 0x0d, 0xd8, 0x0e, 0x90}, {"boost", 0x0f, 0xd8, 0x10, 0x48}};
int gWas[3][2] = {{-1, -1}, {-1, -1}, {-1, -1}};
bool convertersOn()
{
  for (unsigned i = 0; i < 3; i++) {
    const Converter &c = kConverters[i];
    gWas[i][0] = pmicRead(c.control);
    gWas[i][1] = pmicRead(c.output);
    if (gWas[i][0] < 0 || gWas[i][1] < 0) return false;
    if (gWas[i][0] == c.on && gWas[i][1] == c.value) continue;
    if (!pmicWrite(c.output, c.value) || !pmicWrite(c.control, c.on)) return false;
    IOSleep(2);
  }
  return true;
}
void convertersOff()
{
  for (int i = 2; i >= 0; i--) {
    if (gWas[i][0] < 0 || gWas[i][1] < 0) continue;
    pmicWrite(kConverters[i].control, uint8_t(gWas[i][0]));
    pmicWrite(kConverters[i].output, uint8_t(gWas[i][1]));
  }
}

bool railsOn()
{
  use(kMain);
  if (!convertersOn()) {
    IOLog("s9cam: the power chip's converters didn't start\n");
    return false;
  }
  use(*gUse->chip);
  for (unsigned i = 0; i < gUse->railCount; i++) {
    const Rail &r = gUse->rails[i];
    const int before = pmicRead(r.reg);
    if (before < 0) {
      IOLog("s9cam: the power chip at %#x doesn't answer (%s)\n", gChip, r.name);
      return false;
    }
    // the voltage first, with the supply still off, so it never comes up at another one
    if (!(before & 0x80) && before != r.value && !pmicWrite(r.reg, r.value)) return false;
    if (!pmicWrite(r.reg, r.value | 0x80)) return false;
    IOSleep(4);
  }
  return true;
}
void railsOff()
{
  use(*gUse->chip);
  for (int i = int(gUse->railCount) - 1; i >= 0; i--) {
    if (!pmicWrite(gUse->rails[i].reg, gUse->rails[i].value)) IOLog("s9cam: %s didn't switch off\n", gUse->rails[i].name);
    IOSleep(2);
  }
  use(kMain);
  convertersOff();
}

// ---- the lens motor of the camera in use. It is let down in steps before the power goes, as Linux's ak7375.c does, so that it doesn't knock.
constexpr uint32_t kLensTop = 511;
uint32_t gLenses[3];   // where each camera's is; 0: none, or it doesn't answer
uint32_t &lens() { return gLenses[numberOf(gUse)]; }
bool lensMove(uint32_t to)
{
  const Motor &m = *gUse->lens;
  to = to > kLensTop ? kLensTop : to < m.low ? m.low : to;
  const uint8_t bytes[] = {0x00, uint8_t(to >> 1), uint8_t(to << 7)};
  use(m.bus);
  if (!chipSend(bytes, 3)) return false;
  lens() = to;
  return true;
}
// The main camera's aperture: f/1.5 or f/2.4, pushed over by a pulse and staying where it is without power. Samsung's driver closes it when the
// camera opens and opens it as soon as the light is low, so a picture may find it either way. These are the pulses Lineage sent (trace-i2c.txt),
// and iOS's camera always wants f/1.5: the most light.
bool irisOpen()
{
  static const uint8_t ready[][2] = {{0xae, 0x3b}, {0x00, 0x7f}, {0x01, 0xc0}, {0x02, 0x00}}, push[][2] = {{0xa6, 0x7b}, {0x00, 0x00}, {0x01, 0x00}},
                       rest[][2] = {{0xa6, 0x00}, {0x00, 0x7f}, {0x01, 0xc0}};
  use(kIris);
  bool ok = true;
  for (const auto &b : ready) ok = ok && chipSend(b, 2);
  IOSleep(10);
  for (const auto &b : push) ok = ok && chipSend(b, 2);
  IOSleep(11);
  for (const auto &b : rest) ok = chipSend(b, 2) && ok;   // the coil's current ends even if something above failed
  IOSleep(15);
  return ok;
}
// ---- the stabiliser: a controller with a gyroscope of its own that holds the lens against the hand's shaking (Samsung's cam_ois). Without power the
// lens hangs loose in its springs. Supplies, reset (the expander's port 1, bit 6) and commands as Lineage sent them (trace-i2c.txt): 16-bit registers,
// low byte first; 0x0002 the mode (5 holds the lens in the middle, 0 steadies it), 0x0000 runs it. 0x0348 and 0x03d8, the gyroscope's scale, are floats
// from this phone's camera module (0.834); another phone's differ a little.
constexpr Rail kSteadyMain = {"ldo15", 0x2c, 0x58}, kSteadySecond = {"ldo7", 0x09, 0x28};
int gSteadyWant = 2;    // debug.s9camois: 0 no power, 1 held in the middle, 2 steadied; for the next start of the camera
bool gSteady;
int steadyRead(uint16_t reg)
{
  gStuck = false;
  start();
  bool ok = put(uint8_t(gChip << 1)) && put(uint8_t(reg >> 8)) && put(uint8_t(reg));
  uint8_t value = 0;
  if (ok) {
    start();
    ok = put(uint8_t(gChip << 1 | 1));
    if (ok) value = get();
  }
  stop();
  return ok && !gStuck ? value : -1;
}
bool expanderPin(uint8_t bit, bool high)
{
  use(kExpander);
  const int out = pmicRead(0x05), config = pmicRead(0x0d);   // port 1: levels, and which pins are inputs
  if (out < 0 || config < 0) return false;
  return pmicWrite(0x05, uint8_t(high ? out | bit : out & ~bit)) && pmicWrite(0x0d, uint8_t(config & ~bit));
}
bool steadyReset(bool running) { return expanderPin(0x40, running); }
bool sensorReset(const Sensor &sensor, bool running)   // reset is low
{
  if (sensor.expanderReset) return expanderPin(sensor.expanderReset, running);
  pinOut(sensor.reset, running);
  return true;
}
void steadyOff()
{
  if (gSteady) {
    static const uint8_t stopped[] = {0x00, 0x00, 0x00};
    use(kSteady);
    chipSend(stopped, 3);
    IOSleep(2);
  }
  gSteady = false;
  steadyReset(false);
  use(kSecond);
  bool ok = pmicWrite(kSteadySecond.reg, kSteadySecond.value);
  use(kMain);
  ok = pmicWrite(kSteadyMain.reg, kSteadyMain.value) && ok;
  if (!ok) IOLog("s9cam: the stabiliser's supplies didn't switch off\n");
}
void steadyOn()   // after the lens's supplies, which it shares; the camera works without it
{
  static const uint8_t setup[][6] = {{0x00, 0x39, 0x01}, {0x02, 0x38, 0xe8, 0x03}, {0x02, 0x3a, 0xe8, 0x03}, {0x03, 0x48, 0x06, 0x81, 0x55, 0x3f},
                                     {0x03, 0xd8, 0x06, 0x81, 0x55, 0x3f}, {0x00, 0xbe, 0x01}, {0x00, 0x02, 0x05}, {0x00, 0x00, 0x01}};
  static const uint8_t length[] = {3, 4, 4, 6, 6, 3, 3, 3}, steady[] = {0x00, 0x02, 0x00}, go[] = {0x00, 0x00, 0x01};
  gSteady = false;
  if (!gSteadyWant) return;
  if (!steadyReset(false)) {
    IOLog("s9cam: no stabiliser: the pin expander doesn't answer\n");
    return;
  }
  use(kMain);
  bool ok = pmicWrite(kSteadyMain.reg, kSteadyMain.value) && pmicWrite(kSteadyMain.reg, kSteadyMain.value | 0x80);
  use(kSecond);
  ok = ok && pmicWrite(kSteadySecond.reg, kSteadySecond.value) && pmicWrite(kSteadySecond.reg, kSteadySecond.value | 0x80);
  IOSleep(3);
  ok = ok && steadyReset(true);
  IOSleep(30);
  use(kSteady);
  const int first = ok ? steadyRead(0x0001) : -1;
  ok = ok && first >= 0;
  for (unsigned i = 0; ok && i < sizeof setup / sizeof setup[0]; i++) ok = chipSend(setup[i], length[i]);
  if (ok && gSteadyWant > 1) {
    IOSleep(40);
    ok = chipSend(steady, 3) && chipSend(go, 3);
  }
  gSteady = ok;
  IOSleep(2);
  IOLog("s9cam: stabiliser %s (state %#x, then %#x)\n", ok ? gSteadyWant > 1 ? "on" : "holds the lens" : "doesn't answer", first, ok ? steadyRead(0x0001) : -1);
  if (!ok) steadyOff();
}
void lensRailsOff()
{
  const Motor &m = *gUse->lens;
  use(kMain);
  for (int i = int(m.railCount) - 1; i >= 0; i--)
    if (!pmicWrite(m.rails[i].reg, m.rails[i].value)) IOLog("s9cam: %s didn't switch off\n", m.rails[i].name);
}
void lensOn()   // without it the camera works, at whatever distance the lens rests
{
  const Motor &m = *gUse->lens;
  const uint8_t first[] = {0x00, 0x00}, second[] = {0x00, m.ready}, active[] = {0x02, 0x00};
  lens() = 0;
  use(kMain);
  bool ok = true;
  for (unsigned i = 0; i < m.railCount; i++) {
    ok = ok && pmicWrite(m.rails[i].reg, m.rails[i].value) && pmicWrite(m.rails[i].reg, m.rails[i].value | 0x80);
    IOSleep(2);
  }
  IOSleep(10);
  if (ok && m.rear) {
    IOLog("s9cam: aperture %s\n", irisOpen() ? "open" : "doesn't answer");
    steadyOn();
  }
  use(m.bus);
  ok = ok && chipSend(first, 2) && chipSend(second, 2) && chipSend(active, 2) && lensMove(m.rest);
  if (ok) {
    IOLog("s9cam: %s lens motor on\n", gUse->name);
    return;
  }
  lens() = 0;
  IOLog("s9cam: the %s lens motor doesn't answer\n", gUse->name);
  if (gSteady && m.rear) steadyOff();
  lensRailsOff();
}
void lensOff()
{
  if (!lens()) return;
  const Motor &m = *gUse->lens;
  static const uint8_t standby[] = {0x02, 0x40};
  while (lens() != m.park) {
    const uint32_t next = lens() > m.park + 32 ? lens() - 32 : lens() + 32 < m.park ? lens() + 32 : m.park;
    if (!lensMove(next)) break;
    IOSleep(10);
  }
  use(m.bus);
  chipSend(standby, 2);
  lens() = 0;
  if (gSteady && m.rear) steadyOff();
  lensRailsOff();
}

// ---- the light by the rear cameras, on the S2MPB02 (Samsung's leds-s2mpb02.c). Its two levels and the flash's time are the ones of this phone's
// device tree: 180 mA as a lamp, 1 A for up to half a second as a flash. The chip switches it off by itself after that time, the lamp after ten
// seconds; and the driver before it does, with a rest between two flashes.
enum : uint32_t { kDark, kLamp, kFlash };
constexpr uint8_t kLightControl = 0x12, kLightLevels = 0x14, kLightTimes = 0x15;   // the flash's half first, then the lamp's
constexpr uint64_t kLampMost = 8000000000ull, kFlashMost = 400000000ull, kFlashRest = 2000000000ull;   // ns
uint32_t gLight;
uint64_t gLightSince, gFlashEnd;
void light(uint32_t want, uint64_t now)
{
  use(kMain);
  const int was = pmicRead(kLightControl);
  if (want != kDark && (was < 0 || (gPin.rd(at(21) + 4) & 1) || (gPin.rd(at(22) + 4) & 1))) return;   // its two pins can switch it on as well
  const uint8_t dark = uint8_t((was < 0 ? 0 : was & 0x38) | 0x02);   // 3.1 V at least
  bool ok = pmicWrite(kLightControl, dark);
  if (gLight == kFlash) gFlashEnd = now;
  gLight = kDark;
  if (want != kDark && !(want == kFlash && gFlashEnd && now < gFlashEnd + kFlashRest)) {
    ok = ok && pmicWrite(kLightLevels, 10 << 4 | 9) && pmicWrite(kLightTimes, 7 << 4 | 9) &&
         pmicWrite(kLightControl, uint8_t(dark | 0x80 | (want == kLamp ? 0x40 : 0)));
    if (ok) gLight = want;
    else pmicWrite(kLightControl, dark);
    gLightSince = now;
  }
  if (!ok) IOLog("s9cam: the light doesn't answer\n");
}
void lightTime(uint64_t now)
{
  if (gLight != kDark && now - gLightSince > (gLight == kFlash ? kFlashMost : kLampMost)) light(kDark, now);
}

// ---- clocks: camcc-sdm845.c
constexpr uint32_t kGdsc = 0xb134;                              // titan_top_gdsc; its CFG_GDSCR at +4 has bit 16, power-up complete
constexpr uint32_t kSlowAhbRcg = 0x6054, kCciRcg = 0xb0d8;
struct Branch { const char *name; uint32_t cbcr; };
const Branch kOn[] = {{"soc_ahb", 0xb13c}, {"cpas_ahb", 0xb11c}, {"camnoc_axi", 0xb124}, {"cci", 0xb0f0}};
constexpr uint32_t kGccOn[] = {0xb008, 0xb020, 0xb02c};           // gcc-sdm845.c: camera ahb, axi, xo (ahb and xo always run)
uint32_t gAxiWas;
bool off(uint32_t cbcr) { return cbcr >> 31; }

bool crystal(uint32_t rcg)   // CFG: source 0 (19.2 MHz), no divider, no M/N; then update
{
  gCam.wr(rcg + 4, 0);
  gCam.set(rcg, 1);
  for (int i = 0; i < 500 && (gCam.rd(rcg) & 1); i++) spinUs(1);
  return !(gCam.rd(rcg) & 1);
}

bool clocksOn()
{
  gAxiWas = gGcc.rd(0xb020);
  for (uint32_t cbcr : kGccOn) gGcc.set(cbcr, 1);
  spinUs(100);
  const uint32_t ahb = gGcc.rd(0xb008), xo = gGcc.rd(0xb02c);
  if (off(ahb) || off(xo)) {
    IOLog("s9cam: gcc camera clocks off (ahb %#x, xo %#x)\n", ahb, xo);
    return false;
  }
  const uint32_t was = gCam.rd(kGdsc);
  // waits as gdsc_init sets them (EN_REST 2, EN_FEW 2, CLK_DIS 2), no hardware control, no override, not collapsed
  gCam.wr(kGdsc, (was & ~(0xfffu << 12 | 0x7u)) | 0x222u << 12);
  bool on = false;
  for (int i = 0; i < 1000 && !on; i++) {
    on = gCam.rd(kGdsc + 4) & 1u << 16;
    if (!on) spinUs(1);
  }
  if (!on) IOLog("s9cam: titan_top_gdsc stays off (%#x, was %#x)\n", gCam.rd(kGdsc), was);
  if (!on || !crystal(kSlowAhbRcg) || !crystal(kCciRcg) || !crystal(gUse->mclkRcg)) return false;
  bool ok = true;
  for (const Branch &b : kOn) {
    gCam.set(b.cbcr, 1);
    for (int i = 0; i < 200 && off(gCam.rd(b.cbcr)); i++) spinUs(1);
    if (off(gCam.rd(b.cbcr))) {
      IOLog("s9cam: %s stays off (%#x)\n", b.name, gCam.rd(b.cbcr));
      ok = false;
    }
  }
  return ok;
}
void clocksOff()
{
  for (int i = int(sizeof kOn / sizeof kOn[0]) - 1; i >= 0; i--) gCam.clr(kOn[i].cbcr, 1);
  spinUs(10);
  gCam.set(kGdsc, 1);   // SW_COLLAPSE
  gGcc.wr(0xb020, gAxiWas);
}

// PLL2, 960 MHz from the crystal (L 0x32), its even output halved to 480 MHz: camcc-sdm845.c, clk-alpha-pll.c's Fabia type
constexpr uint32_t kPll2 = 0x2000;
bool pllOn()
{
  gCam.wr(kPll2 + 0x4, 0x32);
  gCam.wr(kPll2 + 0x38, 0);
  gCam.wr(kPll2 + 0xc, (gCam.rd(kPll2 + 0xc) & ~(0xfu << 8)) | 1u << 8);
  gCam.set(kPll2, 1u << 23 | 1u << 2);     // UPDATE_BYPASS, RESET_N
  gCam.clr(kPll2, 1);                      // outputs off, standby, out of reset, run
  gCam.wr(kPll2 + 0x2c, 0);
  gCam.set(kPll2, 1u << 2);
  gCam.wr(kPll2 + 0x2c, 1);
  bool locked = false;
  for (int i = 0; i < 1500 && !locked; i++) {
    locked = gCam.rd(kPll2) >> 31;
    if (!locked) spinUs(1);
  }
  gCam.set(kPll2 + 0xc, 7);
  gCam.set(kPll2, 1);
  if (!locked) IOLog("s9cam: pll2 didn't lock (mode %#x)\n", gCam.rd(kPll2));
  return locked;
}
void pllOff()
{
  gCam.clr(kPll2, 1);
  gCam.clr(kPll2 + 0xc, 7);
  gCam.wr(kPll2 + 0x2c, 0);
}

bool rate(const char *name, uint32_t rcg, uint32_t cfg, bool mnd = false)
{
  if (mnd) {   // 1/2: M 1, N ~(2 - 1), D ~2
    gCam.wr(rcg + 8, 1);
    gCam.wr(rcg + 12, 0xfe);
    gCam.wr(rcg + 16, 0xfd);
  }
  gCam.wr(rcg + 4, cfg);
  gCam.set(rcg, 1);
  for (int i = 0; i < 500 && (gCam.rd(rcg) & 1); i++) spinUs(1);
  if (gCam.rd(rcg) & 1) IOLog("s9cam: %s didn't take its rate\n", name);
  return !(gCam.rd(rcg) & 1);
}
// ---- the CCI: i2c-qcom-cci.c, polled
constexpr uint32_t kStatus = 0xc0c, kClear = 0xc08, kGlobalClear = 0xc00;
constexpr uint32_t kResetDone = 1u << 24;
constexpr uint32_t doneBits(unsigned m) { return m ? 1u << 12 | 1u << 16 | 1u << 20 : 1u << 0 | 1u << 4 | 1u << 8; }
constexpr uint32_t errorBits(unsigned m) { return m ? 0x60ee6000 : 0x18000ee6; }
void cciClear()
{
  gBus.wr(kClear, gBus.rd(kStatus));
  gBus.wr(kGlobalClear, 1);
}
uint32_t cciWait(uint32_t bits)
{
  for (int i = 0; i < 20000; i++) {
    const uint32_t s = gBus.rd(kStatus);
    if (s & bits) {
      cciClear();
      return s;
    }
    spinUs(5);
  }
  return 0;
}
bool cciStart()
{
  cciClear();
  gBus.wr(0xc04, 0x7fff7ff7);
  gBus.wr(0x004, 0x0f73f3f7);
  const uint32_t s = cciWait(kResetDone);
  if (!s) IOLog("s9cam: the control bus's reset timed out\n");
  for (uint32_t m = 0x100; m <= 0x200; m += 0x100) {   // each master: 36.9 MHz (480 / 13; the values are for 37.5), fast mode (400 kHz)
    gBus.wr(m, 38u << 16 | 56);
    gBus.wr(m + 0x4, 40u << 16 | 40);
    gBus.wr(m + 0x8, 22u << 16 | 35);
    gBus.wr(m + 0xc, 62);
    gBus.wr(m + 0x10, 6u << 4 | 3);
  }
  return s != 0;
}
// Queues: master m's queue n has its registers at 0x300 + 0x200 m + 0x100 n (EXEC +0, CUR +4, LOAD +0x10)
uint32_t runQueue(unsigned m, unsigned queue)
{
  const uint32_t q = 0x300 + 0x200 * m + 0x100 * queue;
  gBus.wr(q, gBus.rd(q + 4));
  gBus.wr(0x008, 1u << (2 * m + queue));
  return cciWait(doneBits(m) | errorBits(m));
}
// length bytes (up to 3) from the register last pointed at; -1 with the status on failure
int cciRead(unsigned m, uint8_t address, unsigned length, uint32_t *status)
{
  const uint32_t r = 0x410 + 0x200 * m;
  gBus.wr(r, 1u | uint32_t(address) << 4);
  gBus.wr(r, 10u | length << 4);
  *status = runQueue(m, 1);
  if (!*status || *status & errorBits(m)) return -1;
  const uint32_t words = gBus.rd(0x11c + 0x100 * m);
  if (words != 1) {
    IOLog("s9cam: cci: %u words to read, not 1\n", words);
    return -1;
  }
  const uint32_t v = gBus.rd(0x118 + 0x100 * m);   // the first byte isn't data
  int value = 0;
  for (unsigned i = 0; i < length; i++) value = value << 8 | int(v >> (8 * (i + 1)) & 0xff);
  return value;
}
// A 16-bit register of a sensor, two bytes, most significant first
int sensorRead(unsigned m, uint8_t address, uint16_t reg, uint32_t *status)
{
  const uint32_t w = 0x310 + 0x200 * m;
  gBus.wr(w, 1u | uint32_t(address) << 4);
  gBus.wr(w, 9u | 2u << 4 | uint32_t(reg >> 8) << 8 | uint32_t(reg & 0xff) << 16);
  gBus.wr(w, 0x108);
  *status = runQueue(m, 0);
  if (!*status || *status & errorBits(m)) return -1;
  return cciRead(m, address, 2, status);
}
#ifdef S9_CAMERA_TABLES
// ==== The capture path ====
constexpr uint64_t kCsiphy = 0x0ac65000 /* four, 0x1000 apart */, kCsid0 = 0x0acb3000, kIfe0 = 0x0acaf000, kSmmu = 0x15000000;
constexpr uint32_t kPhyLanes[] = {0x000, 0x700, 0x200, 0x400, 0x600};   // data 0, clock, data 1, 2, 3
constexpr uint32_t kFrameBytes = 3328 * 2048;     // room for either camera's frame
uint32_t line() { return gUse->width * 10 / 8; }
uint32_t step() { return (line() + 15) & ~15u; }   // the IFE rounds a line up to 16 bytes
uint32_t picture() { return step() * gUse->height; }
constexpr unsigned kBuffers = 4;   // two with the IFE, the newest complete one, one being read
IOBufferMemoryDescriptor *gBuffer[kBuffers], *gTable;
uint8_t *bytes(unsigned i) { return static_cast<uint8_t *>(gBuffer[i]->getBytesNoCopy()); }
uint32_t address(unsigned i) { return uint32_t(gBuffer[i]->getPhysicalSegment(0, nullptr, 0)); }
void clean(const void *from, size_t length)   // to memory, and out of the cache
{
  for (uintptr_t a = uintptr_t(from) & ~63ull; a < uintptr_t(from) + length; a += 64) __asm__ volatile("dc civac, %0" ::"r"(a) : "memory");
  __asm__ volatile("dsb sy" ::: "memory");
}
unsigned gBank = ~0u, gPages;

constexpr uint32_t kIfeGdsc = 0x9004;
const Branch kCapture[] = {{"ife_0_axi", 0x907c}, {"ife_0", 0x9024}, {"ife_0_cphy_rx", 0x9078},
                           {"ife_0_csid", 0x9050}};
bool captureClocks()
{
  gCam.wr(kIfeGdsc, (gCam.rd(kIfeGdsc) & ~(0xfffu << 12 | 0x7u)) | 0x222u << 12);
  for (int i = 0; i < 1000 && !(gCam.rd(kIfeGdsc + 4) & 1u << 16); i++) spinUs(1);
  if (!(gCam.rd(kIfeGdsc + 4) & 1u << 16)) {
    IOLog("s9cam: ife_0_gdsc stays off (%#x)\n", gCam.rd(kIfeGdsc));
    return false;
  }
  // all from PLL2's 480 MHz (source 1): the PHY's timer 240 MHz, the lane clock, the decoder and the IFE 320 MHz
  if (!rate("csiphytimer", gUse->timerRcg, 0x103) || !rate("cphy_rx", 0x9060, 0x102) || !rate("csid", 0x9038, 0x102) || !rate("ife", 0x900c, 0x102))
    return false;
  bool ok = true;
  gCam.set(gUse->phyCbcr, 1);
  gCam.set(gUse->timerCbcr, 1);
  spinUs(20);
  if (off(gCam.rd(gUse->phyCbcr)) || off(gCam.rd(gUse->timerCbcr))) {
    IOLog("s9cam: the csiphy's clocks stay off\n");
    ok = false;
  }
  for (const Branch &b : kCapture) {
    gCam.set(b.cbcr, 1);
    for (int i = 0; i < 200 && off(gCam.rd(b.cbcr)); i++) spinUs(1);
    if (off(gCam.rd(b.cbcr))) {
      IOLog("s9cam: %s stays off (%#x)\n", b.name, gCam.rd(b.cbcr));
      ok = false;
    }
  }
  return ok;
}
void captureClocksOff()
{
  for (int i = int(sizeof kCapture / sizeof kCapture[0]) - 1; i >= 0; i--) gCam.clr(kCapture[i].cbcr, 1);
  gCam.clr(gUse->timerCbcr, 1);
  gCam.clr(gUse->phyCbcr, 1);
  crystal(gUse->timerRcg);
  crystal(0x9060);
  crystal(0x9038);
  crystal(0x900c);
  gCam.set(kIfeGdsc, 1);
}

// The IFE's DMA streams (sdm845.dtsi's camss: 0x808, 0x810/8, 0xc08, 0xc10/8) through a context bank of their own, set up as
// Sdm845Audio.cpp's smmuSetup does for the ADSP. It maps the frame buffers and nothing else, each page to itself, so a wrong setting here
// ends in an SMMU fault, not in someone else's memory.
constexpr unsigned kTables = 32;   // level 1, up to two level 2 and five level 3 for each buffer
unsigned gTablesUsed = 1;
bool mapBuffer(uint64_t *tables, uint64_t tablesPa, uint64_t from, uint64_t bytes)
{
  unsigned &used = gTablesUsed;
  for (uint64_t pa = from & ~0xfffull; pa < from + bytes; pa += 4096) {
    uint64_t *t = tables;
    for (unsigned shift = 30; shift > 12; shift -= 9) {
      uint64_t &entry = t[pa >> shift & 511];
      if (!entry) {
        if (used == kTables) return false;
        entry = (tablesPa + 4096ull * used++) | 3;
      }
      t = tables + ((entry & ~0xfffull) - tablesPa) / 8;
    }
    t[pa >> 12 & 511] = pa | 1ull << 10 | 2ull << 8 | 1ull << 6 | 3;
  }
  return true;
}

uint32_t cbRd(uint32_t o) { return gSmmu.rd((gPages + gBank) * 4096 + o); }
void cbWr(uint32_t o, uint32_t v) { gSmmu.wr((gPages + gBank) * 4096 + o, v); }
bool streams()
{
  if (gBank != ~0u) return true;   // it stays for the run
  if (!gSmmu.open(kSmmu, 0x80000)) return false;
  const uint32_t idr0 = gSmmu.rd(0x20), idr1 = gSmmu.rd(0x24);
  const unsigned groups = idr0 & 255, banks = idr1 & 255;
  gPages = 1u << (((idr1 >> 28) & 7) + 1);
  if ((idr1 >> 31) || !groups || banks < 2 || (gPages + banks) * 4096u > 0x80000u) return false;
  static const uint32_t kIds[] = {0x808, 0x810 | 8u << 16, 0xc08, 0xc10 | 8u << 16};
  uint64_t used[4] = {};
  unsigned slots[4] = {~0u, ~0u, ~0u, ~0u}, freeSlots[4], nFree = 0;
  for (unsigned i = 0; i < groups; i++) {
    const uint32_t smr = gSmmu.rd(0x800 + 4 * i), s2cr = gSmmu.rd(0xc00 + 4 * i);
    if (!(smr >> 31)) {
      if (nFree < 4) freeSlots[nFree++] = i;
      continue;
    }
    if (((s2cr >> 16) & 3) == 0) used[(s2cr & 255) / 64] |= 1ull << ((s2cr & 255) % 64);
    for (unsigned k = 0; k < 4; k++)
      if (((((smr ^ kIds[k]) & 0x7fff) & ~((smr >> 16) & 0x7fff))) == 0) slots[k] = i;
  }
  for (unsigned b = banks - 1; b-- > 2;) {
    if ((used[b / 64] >> (b % 64)) & 1 || gSmmu.rd((gPages + b) * 4096) & 1) continue;
    gBank = b;
    break;
  }
  if (gBank == ~0u) return false;
  gTable = IOBufferMemoryDescriptor::withOptions((IOOptionBits) kIODirectionInOut | (IOOptionBits) kIOMemoryPhysicallyContiguous, 4096 * kTables,
                                                  4096);
  if (!gTable || gTable->prepare() != kIOReturnSuccess) return false;
  uint64_t *table = static_cast<uint64_t *>(gTable->getBytesNoCopy());
  bzero(table, 4096 * kTables);
  const uint64_t pa = gTable->getPhysicalSegment(0, nullptr, 0);
  for (IOBufferMemoryDescriptor *b : gBuffer)
    if (b && !mapBuffer(table, pa, b->getPhysicalSegment(0, nullptr, 0), kFrameBytes)) return false;
  for (uintptr_t a = uintptr_t(table); a < uintptr_t(table) + 4096 * kTables; a += 64) __asm__ volatile("dc civac, %0" ::"r"(a) : "memory");
  __asm__ volatile("dsb sy" ::: "memory");
  gSmmu.wr(0x1800 + 4 * gBank, 1);
  gSmmu.wr(0x1000 + 4 * gBank, 1u << 16 | 0xfu << 12 | 3u << 8);
  cbWr(0x10, 2u | 7u << 15);
  cbWr(0x30, 28u | 1u << 8 | 1u << 10 | 3u << 12 | 1u << 23);
  cbWr(0x20, uint32_t(pa));
  cbWr(0x24, uint32_t(pa >> 32));
  cbWr(0x28, 0);
  cbWr(0x2c, 0);
  cbWr(0x38, 0x44);
  cbWr(0x3c, 0);
  cbWr(0x618, 0);
  cbWr(0x7f0, 0);
  for (int i = 0; i < 1000 && (cbRd(0x7f4) & 1); i++) spinUs(10);
  cbWr(0x58, cbRd(0x58));
  cbWr(0x0, 1u | 1u << 1 | 1u << 2 | 1u << 5 | 1u << 6 | 1u << 12);
  unsigned next = 0;
  for (unsigned k = 0; k < 4; k++) {
    const bool had = slots[k] != ~0u;
    if (!had) {
      if (next == nFree) {
        IOLog("s9cam: smmu: no free stream group\n");
        return false;
      }
      slots[k] = freeSlots[next++];
    }
    gSmmu.wr(0xc00 + 4 * slots[k], gBank);
    if (!had) gSmmu.wr(0x800 + 4 * slots[k], 1u << 31 | kIds[k]);
    IOLog("s9cam: smmu: stream %#x: %s group %u, smr %#x s2cr %#x, bank %u\n", kIds[k] & 0xffff, had ? "its" : "new", slots[k],
          gSmmu.rd(0x800 + 4 * slots[k]), gSmmu.rd(0xc00 + 4 * slots[k]), gBank);
  }
  return true;
}

// ---- the sensor: 16-bit registers. Up to 8 bytes for registers in a row go out as one write.
bool sensorRun(uint16_t reg, const uint8_t *data, unsigned count)
{
  const uint32_t q = 0x310 + 0x200 * gUse->master;
  uint8_t b[12] = {uint8_t(9u | (count + 2) << 4), uint8_t(reg >> 8), uint8_t(reg)};
  for (unsigned i = 0; i < count; i++) b[3 + i] = data[i];
  gBus.wr(q, 1u | uint32_t(gUse->address) << 4);
  for (unsigned i = 0; i < count + 3; i += 4) gBus.wr(q, uint32_t(b[i]) | uint32_t(b[i + 1]) << 8 | uint32_t(b[i + 2]) << 16 | uint32_t(b[i + 3]) << 24);
  gBus.wr(q, 0x108);
  const uint32_t s = runQueue(gUse->master, 0);
  if (s && !(s & errorBits(gUse->master))) return true;
  IOLog("s9cam: sensor write %#x failed (status %#x)\n", reg, s);
  cciStart();
  return false;
}
bool sensorWrite(uint16_t reg, uint8_t value) { return sensorRun(reg, &value, 1); }
bool sensorWrite16(uint16_t reg, uint16_t value)
{
  const uint8_t b[] = {uint8_t(value >> 8), uint8_t(value)};
  return sensorRun(reg, b, 2);
}
bool sensorTable(const Table &t)
{
  uint8_t run[8];
  unsigned n = 0;
  uint32_t first = 0;
  for (size_t i = 0; i < t.count; i++) {
    const s9cam_reg &r = t.list[i];
    if (r.bytes != 1 && r.bytes != 2) return false;
    // Samsung's sensor writes a run of registers all into the first one, so there each goes by itself
    if (n && (gUse->samsung || r.reg != first + n || n + r.bytes > sizeof run)) {
      if (!sensorRun(uint16_t(first), run, n)) return false;
      n = 0;
    }
    if (!n) first = r.reg;
    if (r.bytes == 2) run[n++] = uint8_t(r.value >> 8);
    run[n++] = uint8_t(r.value);
    if (gUse->samsung && r.reg == 0x6010) {   // its reset; the vendor's list has no wait here
      if (!sensorRun(uint16_t(first), run, n)) return false;
      n = 0;
      IOSleep(10);
    }
    if (r.delay_us) {
      if (!sensorRun(uint16_t(first), run, n)) return false;
      n = 0;
      IOSleep(r.delay_us / 1000 + 1);
    }
  }
  return !n || sensorRun(uint16_t(first), run, n);
}

// ---- CSIPHY: camss-csiphy-3ph-1-0.c's lane_regs_sdm845, which is the same for each data lane but for the clock lane's few values
void phyOn(uint32_t lanes)
{
  // settle: 85 ns + 6 UI (681 MHz link: 734 ps; the rear's 675 MHz gives the same) in 240 MHz ticks, less 6
  const uint32_t kSettle = (85000 + 6 * 734) / 4167 - 6 + (gUse->samsung ? 2 : 0);   // the telephoto's: 594 MHz by its list
  gPhy.wr(0x800, 1);
  IOSleep(6);
  gPhy.wr(0x800, 0);
  gPhy.wr(0x814, 1u << 7 | lanes);
  gPhy.wr(0x818, 1);
  gPhy.wr(0x81c, 2);
  gPhy.wr(0x800, 0);
  for (uint32_t b : kPhyLanes) {
    const bool clock = b == 0x700;
    gPhy.wr(b + 0x04, 0x0c);
    gPhy.wr(b + 0x2c, 0x01);
    gPhy.wr(b + 0x34, 0x0f);
    gPhy.wr(b + 0x1c, 0x0a);
    gPhy.wr(b + 0x14, 0x60);
    if (clock) gPhy.wr(b + 0x28, 0x04);
    gPhy.wr(b + 0x3c, 0xb8);
    gPhy.wr(b + 0x00, clock ? 0x80 : 0x91);
    gPhy.wr(b + 0x08, kSettle);
    if (clock) gPhy.wr(b + 0x0c, 0xa5);
    gPhy.wr(b + 0x10, 0x52);
    gPhy.wr(b + 0x38, clock ? 0x1f : 0xfe);
    gPhy.wr(b + 0x60, 0x00);
    gPhy.wr(b + 0x64, 0x7f);
  }
  for (uint32_t i = 11; i <= 21; i++) gPhy.wr(0x800 + 4 * i, 0);
}
void phyOff()
{
  gPhy.wr(0x814, 0);
  gPhy.wr(0x818, 0);
}

// ---- CSID 0: camss-csid-gen2.c, RDI 0, payload only
bool csidReset()
{
  gCsid.wr(0x78, 1);
  gCsid.wr(0x80, 1);
  gCsid.wr(0x74, 1);
  gCsid.wr(0x80, 1);
  gCsid.wr(0x10, 0x1e);
  for (int i = 0; i < 2000; i++) {
    if (gCsid.rd(0x70) & 1) {
      gCsid.wr(0x78, 1);
      gCsid.wr(0x80, 1);
      return true;
    }
    spinUs(10);
  }
  return false;
}
void csidOn(uint32_t inputs)
{
  const uint32_t cfg = 7u | 0xfu << 12 | 0x2bu << 16;
  gCsid.wr(0x300, cfg);
  gCsid.wr(0x304, 2);
  gCsid.wr(0x310, 1);
  gCsid.wr(0x30c, 0);
  gCsid.wr(0x318, 1);
  gCsid.wr(0x314, 0);
  gCsid.wr(0x328, 1);
  gCsid.wr(0x324, 0);
  gCsid.wr(0x330, 1);
  gCsid.wr(0x32c, 0);
  gCsid.wr(0x308, 0);
  gCsid.wr(0x300, cfg | 1u << 31);
  gCsid.wr(0x100, (gUse->lanes - 1) | inputs << 4 | gUse->phy << 20);   // D-PHY
  gCsid.wr(0x104, 0x41);
  gCsid.wr(0x24, 0xffffffff);
  gCsid.wr(0x44, 0xffffffff);
  gCsid.wr(0x308, 1);
}
void csidOff()
{
  gCsid.wr(0x308, 0);
  gCsid.wr(0x300, gCsid.rd(0x300) & ~(1u << 31));
  gCsid.wr(0x24, 0);
  gCsid.wr(0x44, 0);
}

// ---- IFE 0: camss-vfe-17x.c
bool ifeReset()
{
  gIfe.wr(0x05c, 1u << 31);
  gIfe.wr(0x018, 0x3b9f);
  for (int i = 0; i < 5000; i++) {
    const uint32_t s = gIfe.rd(0x06c);
    if (s >> 31) {
      gIfe.wr(0x064, s);
      gIfe.wr(0x058, 1);
      return true;
    }
    spinUs(10);
  }
  return false;
}
void ifeOn()
{
  gIfe.wr(0x05c, ~0u);
  gIfe.wr(0x060, ~0u);
  for (uint32_t i = 0; i < 3; i++) gIfe.wr(0x2044 + 4 * i, ~0u);
  gIfe.wr(0x226c, 0x82);
  gIfe.wr(0x2080, 0);
  gIfe.wr(0x200c, 0xfffff);
  gIfe.wr(0x211c, 0);
  gIfe.wr(0x2084, 0xffffff);
  gIfe.wr(0x225c, 0xf);
  gIfe.wr(0x221c, 0xff01);
  gIfe.wr(0x2220, 0);
  gIfe.wr(0x2224, 0);
  gIfe.wr(0x2228, 0xff01);
  gIfe.wr(0x2208, 3);
  gIfe.wr(0x2258, picture());
}
// The next frame's place. The IFE queues these, one frame each: an address written twice takes two frames.
void place(uint32_t address)
{
  gIfe.wr(0x2214, address);
  gIfe.wr(0x4ac, 1u << 1);
}
struct Seen { uint32_t starts, done, overflow, violation, rx, rdi, other; };
void look(Seen *seen)   // the interrupt status, read and cleared as vfe_isr and csid_isr do
{
  const uint32_t s0 = gIfe.rd(0x06c), s1 = gIfe.rd(0x070);
  uint32_t bus[3];
  gIfe.wr(0x064, s0);
  gIfe.wr(0x068, s1);
  for (uint32_t i = 0; i < 3; i++) {
    bus[i] = gIfe.rd(0x205c + 4 * i);
    gIfe.wr(0x2050 + 4 * i, bus[i]);
  }
  gIfe.wr(0x058, 1);
  gIfe.wr(0x2068, 1);
  const uint32_t rx = gCsid.rd(0x20), rdi = gCsid.rd(0x40);
  gCsid.wr(0x28, rx);
  gCsid.wr(0x48, rdi);
  gCsid.wr(0x80, 1);
  if (rdi & 1u << 12) seen->starts++;
  if (bus[1] & 1) seen->done++;
  if (bus[0] & 1u << 13) seen->overflow++;
  if (s1 & 1u << 7 || bus[0] & 1u << 14) seen->violation = gIfe.rd(0x07c) | 1u << 31;
  seen->rx |= rx;
  seen->rdi |= rdi;
  seen->other |= bus[0];
}

// What arrived, as numbers only: how much was written, the line length the rows repeat at, and 16 averages across one line pair
unsigned pixel(const uint8_t *row, unsigned x) { return unsigned(row[x / 4 * 5 + x % 4]) << 2 | (row[x / 4 * 5 + 4] >> (2 * (x % 4)) & 3); }
void report(uint8_t *b)
{
  clean(b, kFrameBytes);
  uint32_t last = 0;
  for (uint32_t i = 0; i < kFrameBytes; i += 4)
    if (*reinterpret_cast<uint32_t *>(b + i) != 0xa5a5a5a5) last = i + 4;
  IOLog("s9cam: %u bytes written (a frame is %u, or %u with 16-byte lines)\n", last, line() * gUse->height, picture());
  if (last < 3400 * 200) return;
  const uint32_t kSteps[] = {line(), (line() + 7) & ~7u, step(), (line() + 63) & ~63u};
  uint32_t found = 0, best = ~0u, scores[4];
  for (unsigned k = 0; k < 4; k++) {
    uint32_t sum = 0;
    for (unsigned row = 40; row < 72; row++)
      for (unsigned i = 0; i < line(); i += 5) {
        const int d = int(b[row * kSteps[k] + i]) - int(b[(row + 2) * kSteps[k] + i]);
        sum += uint32_t(d < 0 ? -d : d);
      }
    scores[k] = sum;
    if (sum < best) {
      best = sum;
      found = kSteps[k];
    }
  }
  IOLog("s9cam: line steps %u: %u, %u: %u, %u: %u, %u: %u; it is %u\n", kSteps[0], scores[0], kSteps[1], scores[1], kSteps[2], scores[2], kSteps[3],
        scores[3], found);
  for (unsigned r = 0; r < 2; r++) {   // two rows of the Bayer pattern, its two columns apart
    const uint8_t *row = b + (100 + r) * found;
    char line[200] = "";
    size_t n = 0;
    for (unsigned k = 0; k < 16; k++) {
      uint32_t even = 0, odd = 0;
      const unsigned x0 = (k * gUse->width / 16 + 40) & ~3u;
      for (unsigned i = 0; i < 64; i += 2) {
        even += pixel(row, x0 + i);
        odd += pixel(row, x0 + i + 1);
      }
      n += size_t(snprintf(line + n, sizeof line - n, " %u/%u", even / 32, odd / 32));
    }
    IOLog("s9cam: row %u:%s\n", 100 + r, line);
  }
}

// The start of a capture: mappings, SMMU, clocks, resets
bool gMapped;
bool captureReady()
{
  if (!gBuffer[0]) {
    IOLog("s9cam: no frame buffer\n");
    return false;
  }
  if (!gMapped) gMapped = gPhys.open(kCsiphy, 0x4000) && gCsid.open(kCsid0, 0x1000) && gIfe.open(kIfe0, 0x4000);
  if (!gMapped || !streams() || !captureClocks()) {
    IOLog("s9cam: capture not set up\n");
    return false;
  }
  gPhy.va = gPhys.va + 0x1000 * gUse->phy;
  const bool ife = ifeReset(), csid = csidReset();
  if (!ife || !csid)
    IOLog("s9cam: ife version %#x reset %s; csid version %#x reset %s\n", gIfe.rd(0), ife ? "done" : "timed out", gCsid.rd(0),
          csid ? "done" : "timed out");
  return ife && csid;
}
void captureEnd()
{
  if (gMapped && gBank != ~0u && !off(gCam.rd(0x9024))) {
    gIfe.wr(0x05c, 0);
    gIfe.wr(0x060, 0);
    for (uint32_t i = 0; i < 3; i++) gIfe.wr(0x2044 + 4 * i, 0);
  }
  captureClocksOff();
}
// ==== Video for s9cam.m. The structures and the entitlement are package/s9tools/s9camera.h's; keep the two alike ====
#define S9CAM_ENTITLEMENT "org.unixnu.s9cam.frames"
struct Control { uint32_t version, on, exposure, gain, bars, camera, focus, light; };
struct Header {
  uint32_t version, bytes, width, height, line, exposure, gain, maxExposure, camera, focus;
  uint64_t frame, uptimeNs;
};
constexpr uint32_t kMaxGain = 960;
uint32_t maxExposure() { return gUse->frameLines - gUse->margin; }   // at 30 pictures a second
constexpr uint32_t kSlowest = 2;     // a longer one makes the frame longer, up to this many times
enum : uint8_t { kFree, kQueued, kReady, kReading };

IOLock *gLock;                       // over everything below
Control gControl;
unsigned gControlCount;              // up by one with each change
uint64_t gLastUse;
uint8_t gState[kBuffers];
Header gHeader[kBuffers];
int gNewest = -1;
bool gReader;

uint64_t nowNs()
{
  uint64_t ns;
  absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
  return ns;
}
bool expose(const Control &c)
{
  const uint32_t longest = kSlowest * gUse->frameLines - gUse->margin;
  const uint32_t lines = c.exposure < 4 ? 4 : c.exposure > longest ? longest : c.exposure;
  // The front one is held to 1/24 s against the hand's shaking (s9cam.m), but each of its pictures costs 105 ms of processor: in dim light 20 a second,
  // the shutter closed in between
  const uint32_t least = gUse->twoExposures && lines + gUse->margin > gUse->frameLines ? lines * 6 / 5 : lines;
  const uint32_t frame = least + gUse->margin > gUse->frameLines ? least + gUse->margin : gUse->frameLines;
  const uint32_t gain = c.gain > kMaxGain ? kMaxGain : c.gain;
  if (gUse->samsung)
    return sensorTable(gUse->holdOn) && sensorWrite16(0x0340, uint16_t(frame)) && sensorWrite16(0x0202, uint16_t(lines)) &&
           sensorWrite16(0x0204, uint16_t(32 * 1024 / (1024 - gain))) && sensorWrite16(0x0600, c.bars ? 2 : 0) && sensorTable(gUse->holdOff);
  return sensorTable(gUse->holdOn) && sensorWrite(0x0340, uint8_t(frame >> 8)) && sensorWrite(0x0341, uint8_t(frame)) && sensorWrite(0x0202, uint8_t(lines >> 8)) && sensorWrite(0x0203, uint8_t(lines)) &&
         (!gUse->twoExposures || (sensorWrite(0x0224, uint8_t(lines >> 8)) && sensorWrite(0x0225, uint8_t(lines)))) &&
         sensorWrite(0x0204, uint8_t(gain >> 8)) && sensorWrite(0x0205, uint8_t(gain)) && sensorWrite(0x0600, 0) &&
         sensorWrite(0x0601, c.bars ? 2 : 0) && sensorTable(gUse->holdOff);
}

// A mark in a buffer's last pixels tells which one the IFE has filled
constexpr uint32_t kMark = 0x5a96a569;
uint32_t markAt() { return (step() * (gUse->height - 1) + line() - 12) & ~3u; }
volatile uint32_t *mark(unsigned i) { return reinterpret_cast<volatile uint32_t *>(bytes(i) + markAt()); }
void queue(unsigned i)   // with gLock held (or before the stream runs)
{
  *mark(i) = kMark;
  clean(bytes(i) + markAt(), 4);
  gState[i] = kQueued;
  place(address(i));
}
bool filled(unsigned i)
{
  clean(bytes(i) + markAt(), 4);
  return *mark(i) != kMark;
}

// The telephoto's test: registers to change before it streams (debug.s9telex, one per write: register << 16 | value; 0 forgets them), and what it sends
uint32_t gExtra[32];
unsigned gExtras;                    // both under gLock
bool teleExtras()
{
  if (!gUse->samsung) return true;
  for (unsigned i = 0; i < gExtras; i++) {
    IOLog("s9cam: telephoto: %#06x = %#06x\n", gExtra[i] >> 16, gExtra[i] & 0xffff);
    if (!sensorWrite16(uint16_t(gExtra[i] >> 16), uint16_t(gExtra[i]))) return false;
  }
  gCsid.wr(0x108, 3u | 0x2bu << 4);   // the CSID keeps the last packets' headers. Its line counters (0x370) stay off: with them no frame ever ended (cam59)
  return true;
}
void teleLook()   // while it streams
{
  static const uint16_t kRegs[] = {0x0100, 0x0104, 0x0110, 0x0112, 0x0114, 0x0136, 0x0200, 0x0202, 0x0204, 0x0300, 0x0302, 0x0304, 0x0306, 0x0308, 0x030a, 0x030c, 0x030e,
                                   0x0340, 0x0342, 0x0344, 0x0346, 0x0348, 0x034a, 0x034c, 0x034e, 0x0380, 0x0382, 0x0384, 0x0386, 0x0400, 0x0404, 0x0600, 0x0900, 0x0b0e, 0x3000, 0x30e2, 0x30e4};
  char text[200] = "";
  size_t n = 0;
  for (size_t i = 0; i < sizeof kRegs / sizeof kRegs[0]; i++) {
    uint32_t status = 0;
    n += size_t(snprintf(text + n, sizeof text - n, " %04x=%x", kRegs[i], unsigned(sensorRead(gUse->master, gUse->address, kRegs[i], &status))));
    if (n > 150 || i + 1 == sizeof kRegs / sizeof kRegs[0]) {
      IOLog("s9cam: telephoto has%s\n", text);
      n = 0;
    }
  }
  const uint32_t packet = gCsid.rd(0x130);
  IOLog("s9cam: link: %u packets, %u bad; the last long one %u bytes, type %#x channel %u; short %#x; bytes %u %u\n", gCsid.rd(0x160),
        gCsid.rd(0x168), packet & 0xffff, packet >> 16 & 0x3f, packet >> 22 & 3, gCsid.rd(0x128), gCsid.rd(0x3e0),
        gCsid.rd(0x3e4));
}
void teleMeasure(const uint8_t *b)   // the picture's real size, from a buffer that was zeros
{
  uint32_t last = kFrameBytes;
  while (last && !b[last - 1]) last--;
  uint32_t best[3] = {~0u, ~0u, ~0u}, at[3] = {};
  if (last > 200000)
    for (uint32_t pair = 2000; pair <= 13000; pair++) {   // the Bayer pattern repeats every second row
      uint32_t sum = 0;
      for (uint32_t i = 0; i < 13000; i += 7) {
        const int d = int(b[100000 + i]) - int(b[100000 + pair + i]);
        sum += uint32_t(d < 0 ? -d : d);
      }
      for (unsigned k = 0; k < 3; k++)
        if (sum < best[k]) {
          for (unsigned j = 2; j > k; j--) best[j] = best[j - 1], at[j] = at[j - 1];
          best[k] = sum;
          at[k] = pair;
          break;
        }
    }
  IOLog("s9cam: the last byte that isn't zero is %u; two rows are %u bytes (off by %u), or %u (%u), or %u (%u)\n", last, at[0], best[0], at[1], best[1], at[2], best[2]);
}

// ---- the telephoto beside the main rear camera. From cold the change to it, or back, took 0.9 s of a picture that stood still: supplies, reset and up to
// 3500 registers. So both stay on while the rear camera is in use: the telephoto gets ready between the main one's pictures (its supplies, control
// bus and PHY aren't the other's, and MCLK0, which they share, runs already), waits without streaming, starts while the other still gives the picture, and the decoder changes from one PHY to
// the other after a whole picture. If anything of that fails, the change goes the old way, by run().
enum class Beside : uint8_t { kOff, kHold, kSupplies, kReset, kId, kTables, kReady, kBroken };
struct {
  Beside at;
  bool motor;            // it was tried
  unsigned n;            // the supply, or the table
  size_t next;           // the table's next register
  uint64_t wait, began;
} gBeside;
constexpr uint64_t kMs = 1000000;
void turnTo(const Sensor &sensor)
{
  gUse = &sensor;
  gPhy.va = gPhys.va + 0x1000 * sensor.phy;
}
struct With {            // for a while the functions above are about this one
  const Sensor *was;
  explicit With(const Sensor &sensor) : was(gUse) { turnTo(sensor); }
  ~With() { turnTo(*was); }
};
bool besideStart()       // the one that waits
{
  gCam.set(gUse->phyCbcr, 1);
  if (!rate("csiphytimer", gUse->timerRcg, 0x103)) return false;
  gCam.set(gUse->timerCbcr, 1);
  spinUs(20);
  if (off(gCam.rd(gUse->phyCbcr)) || off(gCam.rd(gUse->timerCbcr))) return false;
  phyOn(gUse->phyLanes);
  return sensorTable(gUse->streamOn);
}
void besideStop()
{
  sensorTable(gUse->streamOff);
  if (!off(gCam.rd(gUse->phyCbcr))) phyOff();   // without its clock the PHY's registers mustn't be touched
}
void besideOff(Beside then)
{
  if (gBeside.at != Beside::kOff && gBeside.at != Beside::kBroken) {
    With with(kTele);
    lensOff();
    gCam.clr(gUse->timerCbcr, 1);
    gCam.clr(gUse->phyCbcr, 1);
    crystal(gUse->timerRcg);
    sensorReset(*gUse, false);
    use(*gUse->chip);
    for (int i = int(gUse->railCount) - 1; i >= 0; i--) {
      if (!pmicWrite(gUse->rails[i].reg, gUse->rails[i].value)) IOLog("s9cam: %s didn't switch off\n", gUse->rails[i].name);
      IOSleep(2);
    }
  }
  gBeside.at = then;
}
void besideFailed(const char *what)
{
  IOLog("s9cam: the telephoto doesn't get ready beside the rear one: %s\n", what);
  besideOff(Beside::kBroken);
}
void besideStep(uint64_t now)   // a few milliseconds of it: the IFE has two buffers, 66 ms
{
  if (now < gBeside.wait || gBeside.at == Beside::kOff || gBeside.at >= Beside::kReady) return;
  const char *failed = nullptr;
  {
    With with(kTele);
    switch (gBeside.at) {
    case Beside::kHold:
      gBeside.began = now;
      gBeside.n = 0;
      gBeside.motor = false;
      if (!sensorReset(*gUse, false)) failed = "its reset";
      gBeside.at = Beside::kSupplies;
      break;
    case Beside::kSupplies: {   // as railsOn, but the converters run already, and what they were is the other camera's to put back
      const Rail &r = gUse->rails[gBeside.n];
      use(*gUse->chip);
      const int before = pmicRead(r.reg);
      if (before < 0 || (!(before & 0x80) && before != r.value && !pmicWrite(r.reg, r.value)) || !pmicWrite(r.reg, r.value | 0x80)) failed = r.name;
      gBeside.wait = nowNs() + 4 * kMs;
      if (++gBeside.n == gUse->railCount) gBeside.at = Beside::kReset;
      break;
    }
    case Beside::kReset:
      if (!sensorReset(*gUse, true)) failed = "its reset";
      gBeside.wait = nowNs() + 13 * kMs;
      gBeside.at = Beside::kId;
      break;
    case Beside::kId: {
      uint32_t status = 0;
      if (sensorRead(gUse->master, gUse->address, gUse->idRegister, &status) != int(gUse->id)) failed = "no answer";
      gBeside.n = 0;
      gBeside.next = 0;
      gBeside.at = Beside::kTables;
      break;
    }
    case Beside::kTables: {
      const Table &t = gBeside.n ? gUse->mode : gUse->start;
      for (unsigned most = 40; most && gBeside.next < t.count && !failed; most--) {   // each register by itself, as in sensorTable
        const s9cam_reg &r = t.list[gBeside.next++];
        if (!(r.bytes == 2 ? sensorWrite16(r.reg, r.value) : sensorWrite(r.reg, uint8_t(r.value)))) failed = "a register";
        const uint32_t ms = r.reg == 0x6010 ? 10 : r.delay_us ? r.delay_us / 1000 + 1 : 0;
        if (ms) {
          gBeside.wait = nowNs() + ms * kMs;
          break;
        }
      }
      if (gBeside.next < t.count) break;
      gBeside.next = 0;
      if (gBeside.n++) {
        gBeside.at = Beside::kReady;
        IOLog("s9cam: the telephoto is ready beside the rear one, after %llu ms\n", (nowNs() - gBeside.began) / kMs);
      }
      break;
    }
    default:
      break;
    }
  }
  if (failed) besideFailed(failed);
}

bool gFailed;
// From the sensor's start to its stop. test: this many frames, for the log; otherwise until the program stops it or goes away.
void stream(unsigned test)
{
  IOLockLock(gLock);
  Control c = gControl;
  unsigned count = gControlCount;
  gNewest = -1;
  for (uint8_t &state : gState)
    if (state != kReading) state = kFree;
  IOLockUnlock(gLock);
  if (test)   // so that what arrives can be told from what was there
    for (unsigned i = 0; i < kBuffers; i++) {
      bzero(bytes(i), kFrameBytes);
      clean(bytes(i), kFrameBytes);
    }
  Seen seen = {};
  uint64_t frames = 0, begun = 0, last = 0, longest = 0;
  unsigned order[2] = {}, unfilled = 0, swapped = 0, starved = 0;
  const Sensor *const base = gUse, *other = &kTele;
  enum { kNone, kAsked, kRuns } change = kNone;   // to `other`: asked for; it streams, and the next whole picture is this one's last
  Control ask = {}, given = {};   // what is asked of it; what it was started with
  uint64_t askedAt = 0, runsFrom = 0, number = 0, gapFrom = 0;
  bool again = false;    // it didn't work here: the other camera by run()
  gBeside.at = Beside::kOff;
  const auto pair = [&](uint32_t camera) { return base == &kRear && !test && kTele.mode.count && camera && gBeside.at != Beside::kBroken; };
  const auto summary = [&](const char *when) {
    IOLog("s9cam: %s%s: %llu frames in %llu ms, longest gap %llu ms; %u unfilled, %u out of turn, %u given up; rx %#x overflow %u violation %#x, smmu fsr %#x\n",
          gUse->name, when, frames, frames > 1 ? (last - begun) / kMs : 0, longest / kMs, unfilled, swapped, starved, seen.rx, seen.overflow, seen.violation, cbRd(0x58));
  };
  if (captureReady() && sensorTable(gUse->start) && sensorTable(gUse->mode) && expose(c)) {
    unsigned n = 0;
    IOLockLock(gLock);
    for (unsigned i = 0; i < kBuffers && n < 2; i++)
      if (gState[i] == kFree) order[n++] = i;
    for (unsigned i = 0; i < n; i++) gState[order[i]] = kQueued;
    IOLockUnlock(gLock);
    ifeOn();
    queue(order[0]);
    queue(order[1]);
    phyOn(gUse->phyLanes);
    csidOn(gUse->csidLanes);
    bool ok = teleExtras() && sensorTable(gUse->streamOn);
    native_s9_camera_on = c.on <= 3 ? c.on : 1;
    last = nowNs();
    while (ok) {
      const uint32_t before = seen.done;
      look(&seen);
      const uint64_t now = nowNs();
      if (seen.done != before) {
        if (frames && now - last > longest) longest = now - last;
        if (!frames) begun = now;
        last = now;
        frames++;
        number++;
        if (gapFrom) {
          IOLog("s9cam: %s camera: changed over in %llu ms, %llu ms from picture to picture\n", gUse->name, (now - askedAt) / kMs, (now - gapFrom) / kMs);
          gapFrom = 0;
        }
        IOLockLock(gLock);
        if (!filled(order[0])) {
          if (filled(order[1])) {
            const unsigned t = order[0];
            order[0] = order[1];
            order[1] = t;
            swapped++;
          } else {
            unfilled++;
          }
        }
        const unsigned done = order[0];
        int next = -1;
        for (unsigned i = 0; i < kBuffers; i++)
          if (gState[i] == kFree) next = int(i);
        if (next < 0 && gNewest >= 0 && gState[gNewest] == kReady) next = gNewest;
        if (next < 0) {   // nothing free: this frame is given up and its buffer goes round again
          starved++;
          next = int(done);
        } else {
          if (gNewest >= 0 && gState[gNewest] == kReady) gState[gNewest] = kFree;
          gState[done] = kReady;
          gHeader[done] = {3, picture(), gUse->width, gUse->height, step(), c.exposure, c.gain, maxExposure(), numberOf(gUse), lens(), number, now};
          gNewest = int(done);
          IOLockWakeup(gLock, &gNewest, false);
        }
        order[0] = order[1];
        order[1] = unsigned(next);
        queue(unsigned(next));
        IOLockUnlock(gLock);
        if (change == kRuns && now > runsFrom + (ask.exposure > other->frameLines ? 110 : 60) * kMs) {
          csidOff();
          gIfe.wr(0x2208, 0);
          spinUs(500);
          summary(" so far");
          const Sensor *const before = gUse;
          turnTo(*other);
          other = before;
          ok = ifeReset() && csidReset();
          ifeOn();
          IOLockLock(gLock);
          queue(order[0]);
          queue(order[1]);
          IOLockUnlock(gLock);
          csidOn(gUse->csidLanes);
          if (ask.exposure != given.exposure || ask.gain != given.gain || ask.bars != given.bars) ok = ok && expose(ask);
          if (ask.focus && ask.focus != given.focus && lens()) lensMove(ask.focus);
          if (ask.light != c.light) light(ask.light <= kFlash ? ask.light : kDark, now);
          c = ask;
          change = kNone;
          gapFrom = last;
          last = nowNs();
          seen = {};
          frames = longest = 0;
          unfilled = swapped = starved = 0;
          With with(*other);
          besideStop();
          if (!ok) IOLog("s9cam: the decoder didn't change over\n");
          continue;
        }
      } else if (now - last > 500000000ull) {
        IOLog("s9cam: no frame for half a second\n");
        break;
      }
      IOLockLock(gLock);
      const bool changed = count != gControlCount;
      const Control old = c;
      const Control wanted = gControl;
      count = gControlCount;
      const bool gone = !test && now > gLastUse + 2000000000ull;
      IOLockUnlock(gLock);
      if (gone) IOLog("s9cam: nobody reads any more\n");
      if (changed) {
        native_s9_camera_on = wanted.on && wanted.on <= 3 ? wanted.on : 1;
        if (wanted.on && kSensors[wanted.camera] != gUse && pair(wanted.camera)) {   // this one goes on as it is until the other gives pictures
          if (change == kNone) {
            askedAt = now;
            change = kAsked;
          }
          ask = wanted;
        } else {
          if (change == kRuns) {
            With with(*other);
            besideStop();
          }
          change = kNone;
          c = wanted;
        }
      }
      if (base == &kRear && !test && kTele.mode.count && gBeside.at == Beside::kOff && (number >= 20 || change == kAsked)) gBeside.at = Beside::kHold;
      besideStep(now);
      if (change == kAsked && gBeside.at == Beside::kBroken) again = true;
      if (change == kAsked && gBeside.at == Beside::kReady) {
        With with(*other);
        if (gUse == &kTele && !gBeside.motor) {
          gBeside.motor = true;
          lensOn();
        } else if (expose(ask) && besideStart()) {
          given = ask;
          given.focus = 0;
          runsFrom = nowNs();
          change = kRuns;
        } else {
          IOLog("s9cam: the %s camera doesn't start beside the other\n", gUse->name);
          besideStop();
          again = true;
        }
      }
      if (again || gone || !c.on || (!test && kSensors[c.camera] != gUse) || (test && frames >= test)) break;
      if (c.exposure != old.exposure || c.gain != old.gain || c.bars != old.bars) ok = expose(c);
      if (c.focus && c.focus != old.focus && lens() && !lensMove(c.focus)) {
        IOLog("s9cam: the lens motor stopped answering at %u\n", lens());
        lensOff();
      }
      if (c.light != old.light && gUse != &kFront) light(c.light <= kFlash ? c.light : kDark, now);
      lightTime(now);
      IOSleep(2);
    }
    if (ok && test && gUse->samsung) teleLook();
    native_s9_camera_on = 0;
    if (gLight != kDark) light(kDark, nowNs());
    sensorTable(gUse->streamOff);
    IOSleep(60);   // the frame under way
    look(&seen);
    csidOff();
    gIfe.wr(0x2208, 0);
    phyOff();
    summary("");
    if (change == kRuns) {
      With with(*other);
      besideStop();
    }
    turnTo(*base);
  }
  besideOff(gBeside.at == Beside::kBroken ? Beside::kBroken : Beside::kOff);
  captureEnd();
  IOLockLock(gLock);
  const int newest = gNewest;
  gNewest = -1;
  if (!again && (test || pair(gControl.camera) || kSensors[gControl.camera] == gUse)) gControl.on = 0;   // else it goes on with the other camera
  IOLockWakeup(gLock, &gNewest, false);
  IOLockUnlock(gLock);
  if (test && newest >= 0) {
    if (gUse->samsung) teleMeasure(bytes(unsigned(newest)));
    report(bytes(unsigned(newest)));
    // the bars stand still: every buffer that took a frame must hold the same picture
    unsigned alike = 0;
    for (unsigned i = 0; i < kBuffers; i++) {
      clean(bytes(i), picture());
      bool same = true;
      for (unsigned row = 0; same && row < gUse->height - 1; row += 7)
        same = !memcmp(bytes(i) + row * step(), bytes(unsigned(newest)) + row * step(), line());
      alike += same;
    }
    IOLog("s9cam: %u of %u buffers hold the same picture\n", alike, kBuffers);
  }
  if (test)   // and no picture stays behind
    for (unsigned i = 0; i < kBuffers; i++) {
      bzero(bytes(i), kFrameBytes);
      clean(bytes(i), kFrameBytes);
    }
}

int frames(struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  if (!IOCurrentTaskHasEntitlement(S9CAM_ENTITLEMENT)) return EPERM;
  if (req->newptr) {
    Control c;
    if (req->newlen != sizeof c) return EINVAL;
    const int e = SYSCTL_IN(req, &c, sizeof c);
    if (e) return e;
    if (c.version != 3 || c.camera >= sizeof kSensors / sizeof kSensors[0]) return EINVAL;
    IOLockLock(gLock);
    gControl = c;
    gControlCount++;
    gLastUse = nowNs();
    IOLockWakeup(gLock, &gControl, false);
    IOLockUnlock(gLock);
    return 0;
  }
  if (!req->oldptr) return SYSCTL_OUT(req, nullptr, sizeof(Header) + kFrameBytes);   // enough for either camera
  if (req->oldlen < sizeof(Header) + kFrameBytes) return ENOMEM;
  uint64_t deadline;
  clock_interval_to_deadline(500, kMillisecondScale, &deadline);
  IOLockLock(gLock);
  gLastUse = nowNs();
  int e = gReader ? EBUSY : 0;
  while (!e && (gNewest < 0 || gState[gNewest] != kReady)) {
    if (!gControl.on) e = ENXIO;
    else if (IOLockSleepDeadline(gLock, &gNewest, deadline, THREAD_ABORTSAFE) != THREAD_AWAKENED) e = EAGAIN;
    if (!e && gReader) e = EBUSY;
  }
  if (e) {
    IOLockUnlock(gLock);
    return e;
  }
  const unsigned i = unsigned(gNewest);
  gState[i] = kReading;
  gReader = true;
  const Header h = gHeader[i];
  IOLockUnlock(gLock);
  clean(bytes(i), h.bytes);
  e = SYSCTL_OUT(req, &h, sizeof h);
  if (!e) e = SYSCTL_OUT(req, bytes(i), h.bytes);
  IOLockLock(gLock);
  gState[i] = kFree;
  gReader = false;
  gLastUse = nowNs();
  IOLockUnlock(gLock);
  return e;
}
#endif

// Power a camera up, check that it is the one expected, take pictures, and switch everything off again. frames: of colour bars, for the test
// (0: until the program stops); without the register lists it ends after the ID.
void run(const Sensor &sensor, unsigned frames)
{
  gUse = &sensor;
  const unsigned borrowed[] = {sensor.reset, sensor.mclk, 17, 18, 19, 20, kMain.sda, kMain.scl, kSecond.sda, kSecond.scl, kMotor.sda, kMotor.scl,
                               kFrontMotor.sda, kFrontMotor.scl,
                               kExpander.sda, kExpander.scl};
  uint32_t saved[sizeof borrowed / sizeof borrowed[0]];
  for (unsigned i = 0; i < sizeof borrowed / sizeof borrowed[0]; i++) saved[i] = gPin.rd(at(borrowed[i]));
  if (!sensor.expanderReset) pinOut(sensor.reset, false);
  for (unsigned i = 6; i < sizeof borrowed / sizeof borrowed[0]; i++) {
    gPin.wr(at(borrowed[i]) + 4, 0);
    gPin.wr(at(borrowed[i]), 0);
  }
  int id = -1;
  if (sensorReset(sensor, false) && railsOn()) {
    // the vendor's lists are for a 24 MHz clock: PLL2's 480 MHz / 10 / 2. The CCI: 480 / 13.
    if (clocksOn() && pllOn() && rate("mclk", sensor.mclkRcg, 0x2113, true) && rate("cci", kCciRcg, 0x119)) {
      gCam.set(sensor.mclkCbcr, 1);
      pinFunc(sensor.mclk, 1, 0, 1);                     // cam_mclk, no pull, 4 mA
      for (unsigned p : kCciPins) pinFunc(p, 1, 3, 0);   // cci_i2c, pull-up, 2 mA
      IOSleep(1);
      sensorReset(sensor, true);
      IOSleep(12);
      uint32_t status = 0;
      id = cciStart() ? sensorRead(sensor.master, sensor.address, sensor.idRegister, &status) : -1;
      if (id < 0) IOLog("s9cam: no answer from the %s sensor (status %#x)\n", sensor.name, status);
      else if (uint32_t(id) != sensor.id || gStage < 2 || frames || !sensor.mode.count) IOLog("s9cam: %s sensor: id %#x, %#x expected\n", sensor.name, id, sensor.id);
#ifdef S9_CAMERA_TABLES
      if (uint32_t(id) == sensor.id && gStage >= 2 && sensor.mode.count) {
        if (sensor.lens) lensOn();
        stream(frames);
        lensOff();
      }
#else
      (void)frames;
#endif
    }
    gCam.clr(sensor.mclkCbcr, 1);
    crystal(sensor.mclkRcg);
    crystal(kCciRcg);
    pllOff();
    clocksOff();
    sensorReset(sensor, false);
    IOSleep(2);
  }
  railsOff();
  use(*sensor.chip);
  bool allOff = true;
  for (unsigned i = 0; i < sensor.railCount; i++) allOff &= pmicRead(sensor.rails[i].reg) == sensor.rails[i].value;
  for (unsigned i = 0; i < sizeof borrowed / sizeof borrowed[0]; i++) gPin.wr(at(borrowed[i]), saved[i]);
  if (!allOff || gStage < 2 || frames || !sensor.mode.count) IOLog("s9cam: %s camera off: gdsc %#x, supplies %s\n", sensor.name, gCam.rd(kGdsc), allOff ? "off" : "NOT OFF");
}

void camThread(void *, wait_result_t)
{
  IOSleep(20000);   // after the boot's own rush
  if (gGcc.open(kGcc, 0x10000) && gCam.open(kCamcc, 0x10000) && gBus.open(kCci, 0x1000) && gPin.open(kTlmm, 0x854000)) {
#ifdef S9_CAMERA_TABLES
    if (gStage >= 2 && gLock && gBuffer[kBuffers - 1]) {
      if (gStage < 4) {
        for (const Sensor *sensor : kSensors) {
          IOLockLock(gLock);
          gControl = {3, 1, 1000, 0, 1, numberOf(sensor), 0, 0};
          IOLockUnlock(gLock);
          run(*sensor, 150);
        }
        IOLockLock(gLock);
        gControl.on = 0;   // also when a sensor never answered
        IOLockUnlock(gLock);
      }
      for (;;) {
        IOLockLock(gLock);
        gControl.on = gControl.on && !gFailed;
        gFailed = false;
        while (!gControl.on && !gAskTele) IOLockSleep(gLock, &gControl, THREAD_UNINT);
        if (!gControl.on) {
          const unsigned test = gAskTele > 1 && kTele.mode.count ? 150 : 0;
          gAskTele = 0;
          if (test) gControl = {3, 1, 1000, 0, 1, numberOf(&kTele), 0, 0};
          IOLockUnlock(gLock);
          run(kTele, test);
          IOLockLock(gLock);
          gControl.on = 0;
          IOLockUnlock(gLock);
          continue;
        }
        const Sensor &sensor = *kSensors[gControl.camera];
        const unsigned count = gControlCount;
        IOLockUnlock(gLock);
        run(sensor, 0);
        IOLockLock(gLock);   // on still, and nothing new asked: the camera never came up
        if (gControl.on && count == gControlCount) gFailed = true;
        if (gFailed) IOLockWakeup(gLock, &gNewest, false);
        IOLockUnlock(gLock);
      }
    }
#endif
    gStage = 1;
    for (const Sensor *sensor : kSensors) run(*sensor, 0);
  } else {
    IOLog("s9cam: can't map the registers\n");
  }
  thread_terminate(current_thread());
}

}  // namespace

#ifdef S9_CAMERA_TABLES
int askTele(struct sysctl_oid *, void *, int, struct sysctl_req *req)   // debug.s9tele: the telephoto's test, once, when no camera is on
{
  int v = 0;
  const int e = SYSCTL_OUT(req, &v, sizeof v);
  if (e || !req->newptr) return e;
  if (req->newlen != sizeof v) return EINVAL;
  const int in = SYSCTL_IN(req, &v, sizeof v);
  if (in) return in;
  if (v != 1 && v != 2) return EINVAL;
  IOLockLock(gLock);
  gAskTele = v;
  IOLockWakeup(gLock, &gControl, false);
  IOLockUnlock(gLock);
  return 0;
}
int teleExtra(struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  int v = int(gExtras);
  const int e = SYSCTL_OUT(req, &v, sizeof v);
  if (e || !req->newptr) return e;
  if (req->newlen != sizeof v) return EINVAL;
  const int in = SYSCTL_IN(req, &v, sizeof v);
  if (in) return in;
  IOLockLock(gLock);
  const bool full = v && gExtras == sizeof gExtra / sizeof gExtra[0];
  if (!v) gExtras = 0;
  else if (!full) gExtra[gExtras++] = uint32_t(v);
  IOLockUnlock(gLock);
  return full ? ENOSPC : 0;
}
SYSCTL_DECL(_debug);
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9telex, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, teleExtra, "I", "the telephoto's test: register << 16 | value, one a write; 0: none");
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9tele, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, askTele, "I", "look for the telephoto sensor once (1), and test its colour bars (2)");
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9camois, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, &gSteadyWant, 0, sysctl_handle_int, "I",
                  "the rear camera's stabiliser, from its next start on: 0 off, 1 holds the lens, 2 steadies");
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9cam, CTLTYPE_OPAQUE | CTLFLAG_RW | CTLFLAG_ANYBODY | CTLFLAG_LOCKED | CTLFLAG_MASKED, nullptr, 0, frames, "S",
                  "the camera's frames, for the program entitled to them (Sdm845Camera.cpp)");
#endif

extern "C" void native_s9_cam_start(void)
{
  if (!PE_parse_boot_argn("s9cam", &gStage, sizeof gStage) || gStage <= 0) return;
  if (gStage >= 4) {
    // MobileGestalt's "still-camera" is whether /arm-io/isp has "camera-rear" (24B156, 0x1b07cede4), and SpringBoard shows Camera's icon only
    // with it (its Info.plist's SBAppTags). An entry of the device tree alone: no service, so nothing matches it.
    IORegistryEntry *soc = IORegistryEntry::fromPath("/arm-io", gIODTPlane), *isp = soc ? new IORegistryEntry : nullptr;
    if (isp && isp->init()) {
      uint32_t one = 1;
      isp->setName("isp");
      isp->setProperty("camera-rear", &one, sizeof one);
      isp->setProperty("camera-front", &one, sizeof one);
      IOLog("s9cam: /arm-io/isp %s\n", isp->attachToParent(soc, gIODTPlane) ? "published" : "NOT published");
    }
    OSSafeReleaseNULL(isp);
    OSSafeReleaseNULL(soc);
  }
#ifdef S9_CAMERA_TABLES
  // now, while memory still has room for 6.5 MB in one piece; the IFE's address register is 32 bits
  for (unsigned i = 0; gStage >= 2 && i < kBuffers; i++) {
    gBuffer[i] = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
        kernel_task, (IOOptionBits) kIODirectionInOut | (IOOptionBits) kIOMemoryPhysicallyContiguous, kFrameBytes, 0xffffc000ull);
    if (gBuffer[i] && gBuffer[i]->prepare() != kIOReturnSuccess) OSSafeReleaseNULL(gBuffer[i]);
    if (!gBuffer[i]) break;
    bzero(bytes(i), kFrameBytes);
    clean(bytes(i), kFrameBytes);   // a dirty line written back later would land on a picture
  }
  if (gStage >= 2) {
    gLock = IOLockAlloc();
    if (gLock && gBuffer[kBuffers - 1]) { sysctl_register_oid(&sysctl__debug_s9cam); sysctl_register_oid(&sysctl__debug_s9camois); sysctl_register_oid(&sysctl__debug_s9tele); sysctl_register_oid(&sysctl__debug_s9telex); }
  }
#else
  if (gStage >= 2) IOLog("s9cam: built without the sensor's tables: stage 1 only\n");
#endif
  thread_t thread;
  if (kernel_thread_start(camThread, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
}
