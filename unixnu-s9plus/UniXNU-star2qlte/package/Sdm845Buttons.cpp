// SPDX-License-Identifier: BSD-2-Clause-Patent
// The S9+'s own keys as iOS buttons (s9buttons=1): the power key and the volume-down key, read from the PM8998's power-on
// peripheral over SPMI, reported through the HID device's buttons sink (HidInputProbe.cpp's native_buttons_set_sink, which
// NativeHidInput registers): report 2, bit 1 Power, bit 3 Volume Decrement.
//
// PM8998's PON is SID 0, peripheral 0x08 (pm8998.dtsi pon@800, qcom,pm8941-pwrkey and -resin); RT_STS (0x10) bit 0 is KPDPWR_N
// (the power key, pressed = 1), bit 1 RESIN_N (volume down on this phone). The volume-up key isn't on the PON. Polled every
// 30 ms from a thread of its own, as the touch driver polls; a change of the pressed set goes to the sink.
//
// SPMI: the PMIC arbiter's observer channel for the peripheral, read only. The channel comes from the arbiter's map, whose
// layout is by version (U-Boot's spmi-msm.c): v2/v3 at core + 0x800, 128 channels, observer stride 0x8000; v5 at core + 0x900,
// 512 channels, observer stride 0x80. SDM845's spmi@c440000: core 0x0c440000, observer 0x0e600000. m5-ss5's v3-only reader
// found no channel for SID 1, which is what a v5 arbiter read as v3 looks like. Lines start "s9buttons:".
//
// Volume Up and Bixby are PM8998 GPIOs (Lineage's gpio_keys: vol_up on GPIO 6, key_wink on GPIO 19, both active low): SID 0,
// peripheral 0xC0 + (n - 1), whose RT_STS (0x10) bit 0 is the pin's input value (Linux's pinctrl-spmi-gpio reads the same). UEFI's
// ButtonsDxe reads them too, so firmware leaves them as pulled-up inputs; this only reads. Volume Up goes to report 2 bit 2 (Volume
// Increment). Bixby has no iPad key, so a press becomes a Home press (native_hid_input_command, which NativeHidInput sends within a
// second): it wakes the lock screen and opens it, since iPad7,1 has no swipe to unlock.
//
// The PON's RT_STS bit 2 is USB_IN (the cable's VBUS): a change goes to Sdm845Battery.cpp (native_s9_battery_cable), so iOS hears of
// the plug within 30 ms instead of at the next 10 s reading.
//
// The same SPMI reader gives the calendar its start: native_s9_rtc_read, the PM8998's RTC plus s9rtc= (s9-rtc-calendar.patch).
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <machine/machine_routines.h>
#include <pexpert/pexpert.h>
#include <sys/sysctl.h>
#include <sys/errno.h>
#include "S9Dark.h"

extern "C" {
extern void (*volatile native_buttons_sink)(void *, uint32_t);   // HidInputProbe.cpp
extern void *volatile native_buttons_sink_context;
extern volatile uint32_t native_hid_input_command;   // HidInputProbe.cpp: 1 asks for one Home press
void native_s9_battery_cable(int present);           // Sdm845Battery.cpp
void native_s9_buttons_start(void);
}

namespace {
constexpr uint64_t kCore = 0x0c440000, kObserver = 0x0e600000;
IOMemoryMap *gCoreMap;
volatile uint32_t *gCore;
unsigned gVersion5;   // 1 for arbiter v5 or later

volatile uint32_t *mapRange(uint64_t pa, uint64_t bytes, IOMemoryMap **map)
{
  IODeviceMemory *d = IODeviceMemory::withRange(pa, bytes);
  *map = d ? d->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
  OSSafeReleaseNULL(d);
  return *map ? reinterpret_cast<volatile uint32_t *>((*map)->getVirtualAddress()) : nullptr;
}

// The observer channel's registers for (sid, pid), or null
struct Channel { IOMemoryMap *map; volatile uint32_t *regs; int number; };
Channel findChannel(unsigned sid, unsigned pid)
{
  Channel c = {nullptr, nullptr, -1};
  if (!gCore) {
    if (!(gCore = mapRange(kCore, 0x1100, &gCoreMap))) return c;
    const uint32_t version = gCore[0];
    gVersion5 = version >= 0x50000000u;
    IOLog("s9buttons: spmi arbiter version %#x (%s)\n", version, gVersion5 ? "v5: map at 0x900" : "v2/v3: map at 0x800");
  }
  const unsigned mapAt = gVersion5 ? 0x900 : 0x800, count = gVersion5 ? 512 : 128;
  for (unsigned i = 0; i < count && c.number < 0; ++i) {
    const uint32_t v = gCore[(mapAt + 4 * i) / 4];
    if (((v >> 16) & 0xf) == sid && ((v >> 8) & 0xff) == pid) c.number = (int) i;
  }
  if (c.number < 0) return c;
  const uint64_t stride = gVersion5 ? 0x80 : 0x8000;
  const uint64_t at = kObserver + stride * (unsigned) c.number;
  volatile uint32_t *page = mapRange(at & ~0xfffull, 0x1000, &c.map);
  c.regs = page ? page + (at & 0xfff) / 4 : nullptr;
  return c;
}

// CMD0 0x0, CONFIG 0x4, STATUS 0x8 (1 done), RDATA0 0x18; the command: extended register read long (1), offset, one byte
int readOnce(const Channel &c, unsigned off)
{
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
// The arbiter drops an observer's read now and then (STATUS bit 3; 0x8 and 0x9 seen), so up to four tries
int readByte(const Channel &c, unsigned off)
{
  if (!c.regs) return -1;
  int v = -1;
  for (unsigned i = 0; i < 4 && v < 0; ++i) v = readOnce(c, off);
  return v;
}

// debug.s9lab (only with s9lab=1, a test entry; root): one register access, for finding what draws power in the dark. Hex throughout:
//   "r ADDR [N]"  N words (1 to 32) of device memory, "w ADDR VALUE [MASK]", "v NAME OFFSET VALUE" an RPMh vote and "q NAME OFFSET" its
//   read back (cmd-db's name), "s SID PERIPHERAL OFFSET" a PMIC byte, "p SID" the type and status of every regulator of that PMIC slave.
// A register whose clock is off resets the phone.
extern "C" uint32_t s9_cmd_db_addr(const char *name);
extern "C" bool s9_rpmh_send(uint32_t addr, uint32_t data, bool read, uint32_t *response);
int s9labSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  char line[80] = {};
  if (!req->newptr) return SYSCTL_OUT(req, line, 1);
  if (req->newlen >= sizeof line) return EINVAL;
  const int e = SYSCTL_IN(req, line, req->newlen);
  if (e) return e;
  char name[16] = {};
  char *at = line + 1;
  const char op = line[0];
  if (op == 'v' || op == 'q') {
    while (*at == ' ') ++at;
    for (unsigned i = 0; i < sizeof name - 1 && *at && *at != ' ';) name[i++] = *at++;
  }
  uint32_t v[4] = {};
  unsigned n = 0;
  for (; n < 4;) {
    while (*at == ' ') ++at;
    char *end = at;
    v[n] = uint32_t(strtoul(at, &end, 16));
    if (end == at) break;
    at = end;
    ++n;
  }
  if (op == 'r' || op == 'w') {
    if (n < (op == 'w' ? 2 : 1) || (v[0] & 3)) return EINVAL;
    if (op == 'r' && (n < 2 || v[1] < 1 || v[1] > 32)) v[1] = 1;
    IOMemoryMap *map = nullptr;
    volatile uint32_t *page = mapRange(v[0] & ~0xfffu, 0x2000, &map);
    if (!page) return ENOMEM;
    volatile uint32_t *reg = page + (v[0] & 0xfff) / 4;
    if (op == 'w') {
      const uint32_t was = n == 3 ? *reg : 0, now = n == 3 ? (was & ~v[2]) | (v[1] & v[2]) : v[1];
      *reg = now;
      __asm__ volatile("dsb sy" ::: "memory");
      IOLog("s9lab: w %#x: %#x -> %#x, reads %#x\n", v[0], was, now, *reg);
    } else {
      for (uint32_t i = 0; i < v[1]; i += 4)
        IOLog("s9lab: r %#x: %#x %#x %#x %#x\n", v[0] + 4 * i, reg[i], i + 1 < v[1] ? reg[i + 1] : 0, i + 2 < v[1] ? reg[i + 2] : 0,
              i + 3 < v[1] ? reg[i + 3] : 0);
    }
    map->release();
    return 0;
  }
  if (op == 'v' || op == 'q') {
    const uint32_t base = s9_cmd_db_addr(name);
    if (!base || n < (op == 'v' ? 2 : 1)) return EINVAL;
    uint32_t before = 0, after = 0;
    const bool r1 = s9_rpmh_send(base + v[0], 0, true, &before);
    const bool w1 = op == 'v' && s9_rpmh_send(base + v[0], v[1], false, nullptr);
    const bool r2 = op == 'v' && s9_rpmh_send(base + v[0], 0, true, &after);
    IOLog("s9lab: %c %s (%#x) +%x: %#x (%d) -> %#x (%d, %d)\n", op, name, base, v[0], before, r1, after, w1, r2);
    return 0;
  }
  if (op == 's' && n == 3) {
    const Channel c = findChannel(v[0], v[1]);
    IOLog("s9lab: s %x %x %x: %#x (channel %d)\n", v[0], v[1], v[2], readByte(c, v[2]), c.number);
    if (c.map) c.map->release();
    return 0;
  }
  if (op == 'p' && n == 1) {
    for (unsigned p = 0x10; p < 0xc0; p++) {
      const Channel c = findChannel(v[0], p);
      if (c.regs) {
        const int type = readByte(c, 0x04);
        // 0x03 and 0x1c-0x22: bucks and their frequency blocks, 0x04 LDOs, 0x21.. LDO4; status 0x08-0x0b, voltage 0x40, mode 0x45, enable 0x46
        if (type > 0)
          IOLog("s9lab: p %x %02x: type %x/%x status %x %x %x %x volt %x %x mode %x enable %x\n", v[0], p, type, readByte(c, 0x05), readByte(c, 0x08),
                readByte(c, 0x09), readByte(c, 0x0a), readByte(c, 0x0b), readByte(c, 0x40), readByte(c, 0x41), readByte(c, 0x45), readByte(c, 0x46));
      }
      if (c.map) c.map->release();
    }
    return 0;
  }
  return EINVAL;
}
}  // namespace
SYSCTL_DECL(_debug);
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9lab, CTLTYPE_STRING | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9labSysctl, "A",
                  "register access for power tests (Sdm845Buttons.cpp)");
namespace {

void buttonsThread(void *, wait_result_t)
{
  int lab = 0;
  if (PE_parse_boot_argn("s9lab", &lab, sizeof lab) && lab) {
    sysctl_register_oid(&sysctl__debug_s9lab);
    IOLog("s9lab: on\n");
  }
  IOSleep(5000);
  const Channel pon = findChannel(0, 0x08);
  if (!pon.regs) {
    IOLog("s9buttons: no SPMI channel for the PON (SID 0, peripheral 0x08)\n");
    thread_terminate(current_thread());
    return;
  }
  // The peripheral's type and subtype (0x04/0x05) say it is the PON; RT_STS as it starts
  IOLog("s9buttons: pon on channel %d: type %#x subtype %#x rt_sts %#x\n", pon.number, readByte(pon, 0x04), readByte(pon, 0x05),
        readByte(pon, 0x10));
  // Volume Up (GPIO 6) and Bixby (GPIO 19): their mode (0x40), digital input (0x42: pull), enable (0x46) and value, as they start
  const Channel volUp = findChannel(0, 0xC0 + 6 - 1), bixby = findChannel(0, 0xC0 + 19 - 1);
  const Channel *const gpios[2] = {&volUp, &bixby};
  for (const Channel *g : gpios)
    IOLog("s9buttons: %s on channel %d: type %#x subtype %#x mode %#x pull %#x en %#x rt_sts %#x\n", g == &volUp ? "gpio6 (volume-up)" :
          "gpio19 (bixby)", g->number, readByte(*g, 0x04), readByte(*g, 0x05), readByte(*g, 0x40), readByte(*g, 0x42),
          readByte(*g, 0x46), readByte(*g, 0x10));
  uint32_t seen = 0, reported = 0, presses = 0, failures = 0, homes = 0;
  int cable = -1;
  // s9fakepwr=<s> (sleep7, a test with nobody at the phone): four Power presses of 300 ms, at <s>, +90, +150 and +240 s of
  // uptime: lock (the panel sleeps), wake, lock, wake. Sdm845Battery.cpp's 10 s readings give the current in each state, and
  // Sdm845Backlight.cpp's power mode readback the panel's own state.
  uint32_t fakeAt = 0;
  PE_parse_boot_argn("s9fakepwr", &fakeAt, sizeof fakeAt);
  static const uint32_t kFakeOffsets[4] = {0, 90, 150, 240};
  unsigned fakeNext = 0;
  uint64_t fakeUntil = 0;
  bool sinkSeen = false;
  // The three inputs in one word: RT_STS bits 0-2 (power, volume down, cable), bit 3 volume up, bit 4 Bixby; -1: a failed read
  const auto inputs = [&]() -> int {
    const int sts = readByte(pon, 0x10);
    if (sts < 0) {
      if (failures++ < 5) IOLog("s9buttons: rt_sts read failed: %d\n", sts);
      return -1;
    }
    const int up = volUp.regs ? readByte(volUp, 0x10) : 1, bx = bixby.regs ? readByte(bixby, 0x10) : 1;   // active low
    return up < 0 || bx < 0 ? -1 : (sts & 7) | (up & 1 ? 0 : 8) | (bx & 1 ? 0 : 16);
  };
  // Reads also come back "done" with a wrong value now and then: until 2026-12-23 each was a phantom press (Power, or Home from Bixby, about one
  // every few minutes: the screen lit itself and apps closed) or a cable pulled for 30 ms. A change counts once three reads 4 ms apart agree.
  int accepted = -1;
  uint32_t odd = 0;
  for (;;) {
    IOSleep(30);
    int now3 = inputs();
    if (now3 < 0) continue;
    if (now3 != accepted) {
      const int first = now3;
      for (unsigned i = 0; i < 2 && now3 == first; ++i) {IOSleep(4); now3 = inputs();}
      if (now3 != first) {
        if (++odd <= 20 || !(odd % 100)) IOLog("s9buttons: ignored a reading that didn't last: %#x, then %#x (%u so far)\n", first, now3, odd);
        continue;
      }
      accepted = first;
    }
    const int sts = accepted & 7;
    const bool upDown = accepted & 8, bixbyDown = accepted & 16;
    uint32_t fake = 0;
    if (fakeAt) {
      uint64_t now = 0;
      absolutetime_to_nanoseconds(mach_absolute_time(), &now);
      const uint64_t ms = now / 1000000;
      if (fakeUntil && ms < fakeUntil) fake = 1u << 1;
      else if (fakeUntil) { fakeUntil = 0; IOLog("s9buttons: fake power press %u released\n", fakeNext); }
      if (!fakeUntil && fakeNext < 4 && ms >= (uint64_t)(fakeAt + kFakeOffsets[fakeNext]) * 1000) {
        fakeUntil = ms + 300;
        fakeNext++;
        fake = 1u << 1;
        IOLog("s9buttons: fake power press %u of 4 (%s) at %llu s\n", fakeNext, fakeNext & 1 ? "lock" : "wake", ms / 1000);
      }
    }
    const uint32_t mask = (sts & 1 ? 1u << 1 : 0) | (upDown ? 1u << 2 : 0) | (sts & 2 ? 1u << 3 : 0) | fake;
    const uint32_t all = mask | (bixbyDown ? 1u << 4 : 0);
    if ((sts & 4 ? 1 : 0) != cable) {
      cable = sts & 4 ? 1 : 0;
      IOLog("s9buttons: cable %s\n", cable ? "in" : "out");
      native_s9_battery_cable(cable);
    }
    void (*sink)(void *, uint32_t) = native_buttons_sink;
    if (sink && !sinkSeen) { sinkSeen = true; IOLog("s9buttons: the HID device's sink is registered\n"); }
    if (all != seen) {
      if (all & ~seen) { presses = presses + 1; native_s9_dark_press(); }
      // Bixby's press (not its release) is one Home press
      if (bixbyDown && !(seen & 1u << 4)) { native_hid_input_command = 1; homes = homes + 1; }
      IOLog("s9buttons: %s%s%s%s%s (press %u, home %u)%s\n", all ? "" : "released", all & 2 ? "power " : "",
            all & 4 ? "volume-up " : "", all & 8 ? "volume-down " : "", all & 16 ? "bixby " : "", presses, homes,
            sink ? "" : ", no sink yet");
      seen = all;
    }
    // Once the sink is there, it gets the set as it is now (a press before NativeHidInput started goes out late, released or not)
    if (sink && mask != reported) {
      sink(native_buttons_sink_context, mask);
      reported = mask;
    }
  }
}
}  // namespace

// The calendar (s9-rtc-calendar.patch): PEGetUTCTimeOfDay asks this when the platform answers 0. The PM8998's RTC is SID 0,
// peripheral 0x60 (pm8998.dtsi rtc@6000, qcom,pm8941-rtc): RTC_EN_CTL 0x46 bit 7, the counter RDATA0-3 at 0x48-0x4B, little endian,
// in seconds. It counts from an arbitrary base and keeps counting while the phone is off; Android's time_daemon keeps the offset to
// UTC, which comes here as s9rtc=<seconds> (UTC minus the counter, read in Lineage). As Linux's rtc-pm8xxx, a carry between the byte
// reads is caught by reading RDATA0 again. The first answer is kept with its mach time, so later calls (wake) do no I/O. Lines start
// "s9rtc:".
extern "C" bool native_s9_rtc_read(clock_sec_t *secs)
{
  static bool known;
  static clock_sec_t base;
  static uint64_t baseAbs;
  if (known) {
    uint64_t ns;
    absolutetime_to_nanoseconds(mach_absolute_time() - baseAbs, &ns);
    *secs = base + (clock_sec_t) (ns / NSEC_PER_SEC);
    return true;
  }
  uint64_t offset = 0;
  static bool declined;
  if (!PE_parse_boot_argn("s9rtc", &offset, sizeof offset) || !offset || !ml_get_interrupts_enabled()) {
    if (!declined) IOLog("s9rtc: not read (offset %llu, interrupts %s)\n", offset, ml_get_interrupts_enabled() ? "on" : "off");
    declined = true;
    return false;
  }
  const Channel rtc = findChannel(0, 0x60);
  if (!rtc.regs) {
    IOLog("s9rtc: no SPMI channel for the RTC (SID 0, peripheral 0x60)\n");
    return false;
  }
  const int en = readByte(rtc, 0x46);
  uint32_t value = 0;
  for (int attempt = 0; attempt < 2; ++attempt) {
    int b[4];
    for (unsigned i = 0; i < 4; ++i) b[i] = readByte(rtc, 0x48 + i);
    const int again = readByte(rtc, 0x48);
    if (b[0] < 0 || b[1] < 0 || b[2] < 0 || b[3] < 0 || again < 0) {
      IOLog("s9rtc: read failed (%d %d %d %d %d)\n", b[0], b[1], b[2], b[3], again);
      return false;
    }
    value = (uint32_t) b[0] | (uint32_t) b[1] << 8 | (uint32_t) b[2] << 16 | (uint32_t) b[3] << 24;
    if (again >= b[0]) break;   // no carry between the reads
  }
  if (en < 0 || !(en & 0x80)) {
    IOLog("s9rtc: the RTC isn't enabled (en_ctl %#x)\n", en);
    return false;
  }
  base = (clock_sec_t) (value + offset);
  baseAbs = mach_absolute_time();
  known = true;
  *secs = base;
  IOLog("s9rtc: counter %u + offset %llu = %lu (channel %d)\n", value, offset, (unsigned long) base, rtc.number);
  return true;
}

extern "C" void native_s9_buttons_start(void)
{
  unsigned on = 0;
  if (!PE_parse_boot_argn("s9buttons", &on, sizeof on) || !on) return;
  thread_t thread = nullptr;
  if (kernel_thread_start(buttonsThread, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
}
