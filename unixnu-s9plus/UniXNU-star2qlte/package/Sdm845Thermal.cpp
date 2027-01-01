// SPDX-License-Identifier: BSD-2-Clause-Patent
// CPU temperatures, frequencies and a thermal limit for the S9+ (s9therm, on unless s9therm=0). One kernel thread, started from
// Sdm845UfsBlock::start after cpuFreq (Sdm845UfsProbe.cpp), every 100 ms:
//
// - reads TSENS v2 (read only, as Sdm845GpuProbe's tempLog): TSENS0's TM at 0xc263000, TSENS1's at 0xc265000, each sensor's
//   status at TM + 0xa0 + 4n, LAST_TEMP bits 11:0 signed in 0.1 C, VALID bit 21. Linux's sdm845 zones: TSENS0 0 aoss0, 1-4
//   cpu0-3, 5 cluster0 (the little cluster's L3/kryo), 6 cluster1, 7-10 cpu4-7, 11/12 gpu top/bottom; TSENS1 0 aoss1, 1 q6
//   modem, 2 mem, 3 wlan, 4 q6 hvx, 5 camera, 6 video, 7 modem;
// - runs each cluster through OSM as Linux's qcom-cpufreq-hw does on sdm845 (v1 layout): domain 0 (CPUs 0-3) at 0x17d43000,
//   domain 1 (CPUs 4-7) at 0x17d45800; 0x0 enable, 0x110 the table (32-byte rows, bits 31:30 source, 7:0 the multiple of 19.2
//   MHz, source 0 = 300 MHz; it ends where a frequency repeats), 0x920 the step asked for, 0x704 bits 9:0 as a multiple of
//   19.2 MHz (Linux's qcom_lmh_get_throttle_freq; logged as "vote"). On this phone 0x704 reads 2995 MHz all the time, above
//   both tables' top step (therm1, therm2), also while the hardware halves single cores' clocks at about 70 C (cam74): debug.s9clock measures;
// - the thermal limit: a cap step per cluster. At or above the trip (s9therm=<C>, default 75) the hottest CPU sensor (TSENS0
//   1-10) lowers the big cluster's cap by one step every 500 ms, then the little one's once the big cap is at its bottom; at the
//   trip + 10 C both caps go to the bottom at once; below the trip - 5 C a cap comes back one step a second, little first;
// - the load governor (s9cpugov=1, the default; 0 keeps each cluster at its cap, which is the top step without heat): each
//   CPU's busy share over the last 100 ms from XNU's own accounting (processor_cpu_load_info: 1 - its idle ticks against the
//   wall time, in hz ticks); per cluster, the busiest CPU. At 85% or more it takes the top step; below, the lowest step at
//   or above 1.25 x the current frequency x the share (schedutil's rule). It lowers a step only after 3 ticks asking for less.
//   Since 2026-12-22 (s9govfast=1, the default when s9govms isn't given) it raises on every 100 ms tick, at 60% to the top step,
//   and lowers only after a second of ticks asking for less: with s9govms=1000 an app's launch ran up to a second at 825 MHz.
// - the touch boost: while the touchscreen reports fingers and for 500 ms after, both clusters go to their top step, so the
//   first frame after a tap doesn't wait for the governor.
// - the frame boost (s9cpuboost=<ms>, 2026-12-16 scroll8-10): while the display validates swaps (NativeLegacyDisplay's
//   native_legacy_swapstat[0] moved since the last tick) and for <ms> after, both clusters go to their top step (under the cap);
//   drawing that stays under 14 swaps a second for 2 s (the Clock icon's second hand) loses it until it speeds up or pauses
//   at once, every tick, not only at the governor's decisions. A frame's work is spread over CoreAnimation's render thread,
//   the Metal plugin's encode thread, the runtime's scheduler and waiter threads and the app, each waiting on the GPU in turn,
//   so no core passes the step-up point and the big cluster sat at 825 MHz through Settings scrolls (6.5-11 frames/s against
//   9-14 at 2.1-2.8 GHz).
// - the camera limit (s9camlimit=LLBBG, 2026-12-24 cam44; sysctl debug.s9camlimit): while a sensor streams, the little cores stay at or below LL00 MHz,
//   the big ones at or below BB00 and the GPU at or below level G (Sdm845GpuProbe.cpp). The viewfinder redraws all the time, so the frame boost held
//   2.4-2.8 GHz and 710 MHz for 15-20 pictures a second, and the battery went from 41 to 45.6 C in 8.5 minutes. 0: no limit.
//   While a video is recorded the big ones may do 1.8 GHz: the encoder is software here, and at 1.4 GHz it lost one picture in six (cam69).
//
// Logged as "s9therm:" lines: the tables at the start, every cap change, and every 10 s a line with each sensor group, each
// cluster's step, cap, LMh vote, average MHz and busiest share over those 10 s, and the time spent throttled.
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <pexpert/pexpert.h>
#include <sys/proc.h>
#include <sys/sysctl.h>
#include "S9Dark.h"

struct processor;
extern "C" {
void native_s9_therm_start(void);
volatile unsigned native_s9_cpu_bus;     // the bus level the CPUs want; Sdm845GpuProbe.cpp's governor votes at least that
unsigned native_s9_therm_cpu_mhz(unsigned cpu);   // for Sdm845GpuProbe's s9stuck lines
void native_s9_ufs_log_flush(void);   // Sdm845UfsProbe.cpp
void native_ufs_box(uint32_t out[4]);   // Sdm845UfsProbe.cpp, for the black box
void native_wdog_rescue(void);          // Sdm845UfsProbe.cpp: feeds the watchdog when its own thread has been quiet over 6 s
void s9_lin_get(const char **base, uint32_t *total, uint32_t *cap);   // s9-pmsg-console.patch: the console's byte count
extern uint32_t s9_ipi_poll_handled __attribute__((weak_import));   // s9-ipi-poll.patch
extern uint32_t s9_ipi_poll_capped __attribute__((weak_import));    // s9-ipi-poll.patch: idle pops capped (0: polling never ran)
extern volatile uint32_t native_s9_camera_on;   // Sdm845Camera.cpp
volatile uint32_t native_s9_camera_limit = 14144;   // LLBBG, 0 none: 1.4 GHz, 1.4 GHz, 520 MHz (cam44: 24.7 pictures/s with it, 24-25 without)
extern volatile uint32_t native_s9_touch_reports __attribute__((weak_import));   // Sdm845TouchProbe: finger reports so far
extern volatile uint32_t armcpu_core_sgi[8];                         // ArmCpu: SGIs each core took (LegacyDisplayProbe's s9smp:)
extern volatile uint32_t native_legacy_swapstat[16] __attribute__((weak_import));   // NativeLegacyDisplay: [0] swaps validated
// XNU's (osfmk/kern/processor.c, processor.h, clock.h); the board is linked into the kernel
extern struct processor *processor_array[];
extern unsigned int real_ncpus;
extern uint32_t hz_tick_interval;
void processor_cpu_load_info(struct processor *processor, unsigned int ticks[4]);   // CPU_STATE_USER, SYSTEM, IDLE, NICE
struct processor *thread_bind(struct processor *processor);
boolean_t ml_set_interrupts_enabled(boolean_t enable);
}

namespace {
constexpr unsigned kRecordingMhz = 1800;   // the big cores' limit while a video is recorded, instead of s9camlimit's
constexpr unsigned kTickMs = 100, kSteps = 40;
constexpr uint64_t kDomainBase[2] = {0x17d43000, 0x17d45800};

volatile uint32_t *mapRange(uint64_t pa, uint64_t bytes, IOMemoryMap **map)
{
  IODeviceMemory *d = IODeviceMemory::withRange(pa, bytes);
  *map = d ? d->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
  OSSafeReleaseNULL(d);
  return *map ? reinterpret_cast<volatile uint32_t *>((*map)->getVirtualAddress()) : nullptr;
}

struct Domain {
  IOMemoryMap *map;
  volatile uint32_t *r;
  unsigned steps, mhz[kSteps];
  unsigned step, cap, lowerAsks;    // the step written, the thermal cap, ticks in a row asking for less
  unsigned top;                     // the highest step allowed: the table's top, or s9cpumax's
  unsigned floor;                   // the lowest step the governor picks: 0, or s9cpumin's
  uint64_t lastChangeMs;            // when the governor last changed the step (s9govdwell)
  int lastBusiest;                  // the busiest share behind the last decision (permille), for s9govlog
  unsigned firstCpu, cpus;
  uint64_t mhzMs, ms, busyMax;      // over the current 10 s report: MHz x ms, ms, the highest share seen (permille)
  uint64_t cappedMs;                // the whole run: ms with the cap below the top
  unsigned changes;                 // step writes in the current report
  uint64_t boostMs;                 // ms of the current report under the frame boost (s9cpuboost)
};
Domain gDom[2];

struct Tsens { IOMemoryMap *map; volatile uint32_t *tm; };
Tsens gTs[2];

// 0.1 C, or a value below -2000 when the sensor isn't valid
int sensor(unsigned unit, unsigned n)
{
  if (!gTs[unit].tm) return -2730;
  const uint32_t v = gTs[unit].tm[(0xa0 + 4 * n) / 4];
  if (!(v & (1u << 21))) return -2730;
  return int32_t(v << 20) >> 20;
}

void fmt(int d, char *out, size_t cap)
{
  if (d < -2000) { snprintf(out, cap, "?"); return; }
  const int a = d < 0 ? -d : d;
  snprintf(out, cap, "%s%d.%d", d < 0 ? "-" : "", a / 10, a % 10);
}

bool domainOpen(unsigned d)
{
  Domain &dom = gDom[d];
  if (!(dom.r = mapRange(kDomainBase[d], 0x1000, &dom.map))) return false;
  unsigned prev = 0;
  for (unsigned i = 0; i < kSteps; i++) {
    const uint32_t data = dom.r[(0x110 + i * 32) / 4];
    const unsigned f = (data >> 30) ? (data & 0xff) * 192 / 10 : 300;
    if (i && f == prev) break;
    dom.mhz[dom.steps++] = prev = f;
  }
  char row[220];
  unsigned used = 0;
  for (unsigned i = 0; i < dom.steps && used < sizeof(row) - 8; i++) used += (unsigned) snprintf(row + used, sizeof(row) - used, " %u", dom.mhz[i]);
  const uint32_t enabled = dom.r[0], state = dom.r[0x920 / 4];
  IOLog("s9therm: domain %u: enable %x, step %u, vote %u MHz, %u steps:%s\n", d, enabled, state,
        (dom.r[0x704 / 4] & 0x3ff) * 192 / 10, dom.steps, row);
  if (!(enabled & 1) || !dom.steps) return false;
  dom.step = state < dom.steps ? state : dom.steps - 1;
  // s9cpumax=<MHz> (A1, 2026-11-28): no step above that frequency, for finding a clock that is safe on xnu-12377
  int maxMhz = 0;
  dom.top = dom.steps - 1;
  if (PE_parse_boot_argn("s9cpumax", &maxMhz, sizeof maxMhz) && maxMhz > 0)
    while (dom.top > 0 && dom.mhz[dom.top] > unsigned(maxMhz)) dom.top--;
  dom.cap = dom.top;
  // s9cpumin=<MHz> (2026-12-02): the governor's lowest step is the first at or above that frequency (never above the top), to
  // test whether a-clk's lockup came with the low steps. s9cpumin0=<MHz> (little) and s9cpumin1=<MHz> (big) set one cluster's
  // floor and win over s9cpumin, to tell which cluster's low steps lock 24B156 up (gov1 against gov2)
  int minMhz = 0;
  dom.floor = 0;
  PE_parse_boot_argn("s9cpumin", &minMhz, sizeof minMhz);
  PE_parse_boot_argn(d ? "s9cpumin1" : "s9cpumin0", &minMhz, sizeof minMhz);
  if (minMhz > 0)
    while (dom.floor < dom.top && dom.mhz[dom.floor] < unsigned(minMhz)) dom.floor++;
  return true;
}

// s9l3=<MHz> (2026-12-03): the L3's OSM row, set once at the start (the fastest at or below that). UEFI's CpuPerfDxe leaves the
// L3 at its top (1478 MHz), and it shares its rail with the little cluster; box4 died within 100 ms of a little step write
// (1766 -> 1324 MHz) with everything else healthy, and every lockup so far had little free to drop. Linux's osm-l3 moves the L3
// with the CPUs. Logs the L3's table either way.
Domain gL3;
void l3Open()
{
  Domain &l3 = gL3;
  if (!(l3.r = mapRange(0x17d41000, 0x1000, &l3.map))) return;
  unsigned prev = 0;
  for (unsigned i = 0; i < kSteps; i++) {
    const uint32_t data = l3.r[(0x110 + i * 32) / 4];
    const unsigned f = (data >> 30) ? (data & 0xff) * 192 / 10 : 300;
    if (i && f == prev) break;
    l3.mhz[l3.steps++] = prev = f;
  }
  char row[220];
  unsigned used = 0;
  for (unsigned i = 0; i < l3.steps && used < sizeof(row) - 8; i++) used += (unsigned) snprintf(row + used, sizeof(row) - used, " %u", l3.mhz[i]);
  const uint32_t enabled = l3.r[0], state = l3.r[0x920 / 4];
  IOLog("s9therm: L3: enable %x, step %u, %u steps:%s\n", enabled, state, l3.steps, row);
  int want = 0;
  if (!(enabled & 1) || !l3.steps || !PE_parse_boot_argn("s9l3", &want, sizeof want) || want <= 0) return;
  unsigned step = 0;
  while (step + 1 < l3.steps && l3.mhz[step + 1] <= unsigned(want)) step++;
  l3.r[0x920 / 4] = step;
  __asm__ volatile("dsb sy" ::: "memory");
  IOLog("s9therm: L3: step %u -> %u (%u MHz), reads back %u\n", state, step, l3.mhz[step], l3.r[0x920 / 4]);
}

// The L3 and DDR follow the big cluster (2026-12-22, uw39). Until then the L3 stayed at UEFI's step 7 (940 of 1478 MHz) and only the GPU's
// governor voted for DDR, so with the GPU quiet DDR sat at its lowest working level: opening a Settings page is 1-2 s of plain CPU work with
// nothing drawn, all of it on slow memory. With the big cluster at 1500 MHz or more the L3 goes to its top (s9l3gov=0: stays put) and
// native_s9_cpu_bus asks the GPU's governor, which has the only DDR vote here, for at least bus level s9cpubus (default 5; 0: as before).
// A thermal cap that takes the big cluster below 1500 MHz lets both go; a smaller one must not (the first minutes after a boot touch the
// trip often, and until uw45 a cap of one step dropped both).
// Measured within one boot (uw44, settings.sh, three rounds each): 15.9-17.2 s of freezes without, 9.8-10.0 s with, and holding both
// clusters at the top besides adds nothing (9.7-9.9 s).
// debug.s9mem switches it in a running system, for comparing within one boot (boots differ more than this does): 1 the L3, 2 DDR, 4 both
// clusters held at their cap; 3 by default.
int gL3Gov = 1, gCpuBusMax = 5, gL3Force = -1;
volatile int gMemFollow = 3;
unsigned gL3Idle;
uint32_t gL3Changes;
void l3Step(unsigned step)
{
  Domain &l3 = gL3;
  if (!l3.r || step >= l3.steps || step == l3.step) return;
  l3.r[0x920 / 4] = step;
  __asm__ volatile("dsb sy" ::: "memory");
  l3.step = step;
  gL3Changes++;
}
void memoryFollow(bool fast)
{
  native_s9_cpu_bus = fast && gCpuBusMax > 0 && (gMemFollow & 2) ? unsigned(gCpuBusMax) : 0;
  if (gL3Force >= 0) l3Step(unsigned(gL3Force));
  // Dark (S9Dark.h): the lowest step, unless a cluster has work
  else if (gL3Gov) l3Step(fast && (gMemFollow & 1) ? gL3.steps - 1 : s9Dark(kDarkClocks) && gDom[0].mhz[gDom[0].step] < 1000 ? 0 : gL3Idle);
}

void boxMark(unsigned phase, unsigned d, unsigned from, unsigned to);   // below, with the box
uint32_t gWrites;   // OSM step writes, for the marker

void setStep(Domain &dom, unsigned step)
{
  if (step == dom.step) return;
  const unsigned d = unsigned(&dom - gDom);
  gWrites++;
  boxMark(1, d, dom.step, step);
  dom.r[0x920 / 4] = step;
  __asm__ volatile("dsb sy" ::: "memory");
  boxMark(2, d, dom.step, step);
  dom.step = step;
  dom.changes++;
}

// Each CPU's busy share in permille since the last call, or -1 for none (the first call, or a CPU XNU doesn't have). From the
// idle time: recount_processor_usage brings a CPU's idle time up to date even while it is still idle, where user and system
// time are only added at transitions. A CPU whose idle time never moves reads 100% busy, which is the old behaviour (top step).
int gBusy[8];
void loadSample(uint64_t now)
{
  static unsigned prevIdle[8];
  static uint64_t prevAt;
  const unsigned n = real_ncpus < 8 ? real_ncpus : 8;
  const uint64_t wallTicks = prevAt && hz_tick_interval ? (now - prevAt) / hz_tick_interval : 0;
  for (unsigned i = 0; i < 8; i++) {
    gBusy[i] = -1;
    if (i >= n || !processor_array[i]) continue;
    unsigned ticks[4] = {0, 0, 0, 0};
    processor_cpu_load_info(processor_array[i], ticks);
    if (wallTicks) {
      const unsigned di = ticks[2] - prevIdle[i];
      gBusy[i] = di >= wallTicks ? 0 : int((wallTicks - di) * 1000 / wallTicks);
    }
    prevIdle[i] = ticks[2];
  }
  prevAt = now;
}

// The black box (s9box, on unless s9box=0; 2026-12-03): a record every tick in pmsg, which a warm reset keeps, so a silent
// lockup (the console stops, then the watchdog resets the phone ~30 s later with no panic: root43-46, gov1/4/6/7/9) leaves
// what the clocks, the console and UFS were doing up to it. RtLogDxe's layout, as s9-pmsg-console.patch's: byte n of the log
// at 0x400 + 2048 * (n / 1024) + n % 1024 and again 1 KiB later (the second copy survives the reset). Two boxes, at log
// offsets 0xF000 and 0xF800, in the end of RtLogDxe's 64 KiB that its log never reaches (it ends near 48 KiB: gov1-gov9).
// Each box: "S9BOX002", the records written (u32), the calendar seconds at the start (u32), then 63 records of 8 words in a
// ring (6.3 s): seq, ms since this thread started, little step | big step << 8 | hottest CPU sensor (0.1 C, u16) << 16, the
// console's byte count, UFS commands completed, UFS state (native_ufs_box's out[2]), cross-core signals handled by polling,
// and a check word (a multiply hash of the other seven, box-decode.py's check()). box-decode.py reads it back from a run's .pmsg.
constexpr uint64_t kPmsgPhys = 0xA13C0000ULL;
constexpr uint32_t kPmsgSize = 0x40000, kBoxRecords = 63;
constexpr uint32_t kBoxLog[2] = {0xF000, 0xF800};
IOMemoryMap *gPmsgMap;
volatile uint8_t *gPmsg;
uint32_t gBoxSeq;

void boxByte(uint32_t n, uint8_t b)
{
  volatile uint8_t *p = gPmsg + 0x400 + 2048 * (n / 1024) + n % 1024;
  p[0] = b;
  p[1024] = b;
}

void boxWord(uint32_t n, uint32_t v)
{
  for (unsigned i = 0; i < 4; i++) boxByte(n + i, uint8_t(v >> (8 * i)));
}

void boxOpen()
{
  int on = 1;
  PE_parse_boot_argn("s9box", &on, sizeof on);
  if (!on) return;
  IODeviceMemory *d = IODeviceMemory::withRange(kPmsgPhys, kPmsgSize);
  gPmsgMap = d ? d->map(kIOMapAnywhere | kIOMapWriteCombineCache) : nullptr;   // as the kernel's ml_io_map_wcomb of it
  OSSafeReleaseNULL(d);
  if (!gPmsgMap) {
    IOLog("s9box: can't map pmsg\n");
    return;
  }
  gPmsg = reinterpret_cast<volatile uint8_t *>(gPmsgMap->getVirtualAddress());
  clock_sec_t secs = 0;
  clock_usec_t usecs = 0;
  clock_get_calendar_microtime(&secs, &usecs);
  static const char kMagic[8] = {'S', '9', 'B', 'O', 'X', '0', '0', '3'};   // 003: w[3] carries the watchdog's ages (002: the hash check word, 001: box1's XOR)
  for (unsigned b = 0; b < 2; b++) {
    for (uint32_t i = 16; i < 16 + kBoxRecords * 32 + 16; i++) boxByte(kBoxLog[b] + i, 0);   // and the write marker
    for (unsigned i = 0; i < 8; i++) boxByte(kBoxLog[b] + i, uint8_t(kMagic[i]));
    boxWord(kBoxLog[b] + 8, 0);
    boxWord(kBoxLog[b] + 12, uint32_t(secs));
  }
  __asm__ volatile("dsb sy" ::: "memory");
  IOLog("s9box: recording every %u ms in pmsg (log offsets %x and %x, %u records), start %lu\n", kTickMs, kBoxLog[0], kBoxLog[1],
        kBoxRecords, (unsigned long) secs);
}

void boxRecord(uint64_t ms, int hot)
{
  if (!gPmsg) return;
  const char *lin = nullptr;
  uint32_t total = 0, cap = 0;
  s9_lin_get(&lin, &total, &cap);
  uint32_t ufs[4] = {0, 0, 0, 0};
  native_ufs_box(ufs);
  uint32_t w[8];
  w[0] = gBoxSeq;
  w[1] = uint32_t(ms);
  w[2] = (gDom[0].step & 0xff) | ((gDom[1].step & 0xff) << 8) | (uint32_t(uint16_t(int16_t(hot))) << 16);
  w[3] = (total & 0xffff) | (ufs[3] << 16);   // S9BOX003: the console's byte count (16 bits), the watchdog's ages
  w[4] = ufs[0];
  w[5] = ufs[2];
  w[6] = &s9_ipi_poll_handled ? s9_ipi_poll_handled : 0xffffffffU;
  // A multiply hash, not an XOR: box1's XOR let a record through with the same bit flipped in two words
  uint32_t h = 0x53394258U;
  for (unsigned i = 0; i < 7; i++) { h = (h ^ w[i]) * 0x9E3779B1U; h ^= h >> 15; }
  w[7] = h;
  const uint32_t at = 16 + (gBoxSeq % kBoxRecords) * 32;
  for (unsigned b = 0; b < 2; b++) {
    for (unsigned i = 0; i < 8; i++) boxWord(kBoxLog[b] + at + 4 * i, w[i]);
    boxWord(kBoxLog[b] + 8, gBoxSeq + 1);
  }
  __asm__ volatile("dsb sy" ::: "memory");
  gBoxSeq++;
}

// The write marker (2026-12-03): 16 bytes after each box's records (log offsets 0xF7F0 and 0xFFF0), set just before and just
// after every OSM step write: "S9WR", us since the thread started, phase (1 before, 2 after) << 28 | domain << 24 | writes
// (8 bits) << 16 | from step << 8 | to step, and a check word. box4, l3a and usb0 all died at the same tick (84.1 s), box4's
// console ending on a little step write; a marker left at phase 1 means the write itself never completed.
uint64_t gThermStart;
void boxMark(unsigned phase, unsigned d, unsigned from, unsigned to)
{
  if (!gPmsg) return;
  uint64_t ns = 0;
  absolutetime_to_nanoseconds(mach_absolute_time() - gThermStart, &ns);
  uint32_t w[4] = {0x52573953U, uint32_t(ns / 1000ULL), (phase << 28) | ((d & 0xf) << 24) | ((gWrites & 0xff) << 16) | ((from & 0xff) << 8) | (to & 0xff), 0};
  uint32_t h = 0x53394258U;
  for (unsigned i = 0; i < 3; i++) { h = (h ^ w[i]) * 0x9E3779B1U; h ^= h >> 15; }
  w[3] = h;
  for (unsigned i = 0; i < 4; i++) boxWord(kBoxLog[0] + 16 + kBoxRecords * 32 + 4 * i, w[i]);   // box 1's tail: the poll stats
  __asm__ volatile("dsb sy" ::: "memory");
}

// The cross-core poll's state (2026-12-03), every tick in the second box's tail (log offset 0xFFF0): "S9IP", idle pops capped,
// SGIs taken by all cores, check. dpu1 and wdog1 had no signal handled by polling all boot and both died at ~155 s (box
// clock), wdog1's watchdog last fed 27 s before; capped 0 means polling never switched on, capped moving with handled 0
// means the SGIs themselves arrived that boot.
void boxPoll()
{
  if (!gPmsg) return;
  uint32_t sgi = 0;
  for (unsigned c = 0; c < 8; c++) sgi += armcpu_core_sgi[c];
  uint32_t w[4] = {0x50493953U, &s9_ipi_poll_capped ? s9_ipi_poll_capped : 0xffffffffU, sgi, 0};
  uint32_t h = 0x53394258U;
  for (unsigned i = 0; i < 3; i++) { h = (h ^ w[i]) * 0x9E3779B1U; h ^= h >> 15; }
  w[3] = h;
  for (unsigned i = 0; i < 4; i++) boxWord(kBoxLog[1] + 16 + kBoxRecords * 32 + 4 * i, w[i]);
}

unsigned gTopAt = 850;   // the busy share (permille) that takes the top step
unsigned govern(Domain &dom)
{
  int busiest = -1;
  for (unsigned c = dom.firstCpu; c < dom.firstCpu + dom.cpus && c < 8; c++)
    if (gBusy[c] > busiest) busiest = gBusy[c];
  dom.lastBusiest = busiest;
  if (busiest < 0) return dom.top;   // no load figures: stay at the top, as before
  if (uint64_t(busiest) > dom.busyMax) dom.busyMax = uint64_t(busiest);
  if (busiest >= int(gTopAt)) return dom.top;
  const uint64_t need = uint64_t(dom.mhz[dom.step]) * uint64_t(busiest) * 5 / 4000;
  unsigned want = dom.floor;
  while (want < dom.top && dom.mhz[want] < need) want++;
  return want;
}

int s9memSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  int v = gMemFollow;
  const int e = SYSCTL_OUT(req, &v, sizeof v);
  if (e || !req->newptr) return e;
  if (req->newlen != sizeof v) return EINVAL;
  const int in = SYSCTL_IN(req, &v, sizeof v);
  if (in) return in;
  if (v < 0 || v > 7) return EINVAL;
  gMemFollow = v;
  IOLog("s9therm: s9mem %d\n", v);
  return 0;
}
}  // namespace
SYSCTL_DECL(_debug);
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9mem, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9memSysctl, "I",
                  "the L3 (1) and DDR (2) follow the big cluster, clusters held at their cap (4)");

int s9camLimitSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  int v = int(native_s9_camera_limit);
  const int e = SYSCTL_OUT(req, &v, sizeof v);
  if (e || !req->newptr) return e;
  if (req->newlen != sizeof v) return EINVAL;
  const int in = SYSCTL_IN(req, &v, sizeof v);
  if (in) return in;
  if (v < 0 || v > 99999) return EINVAL;
  native_s9_camera_limit = uint32_t(v);
  IOLog("s9therm: s9camlimit %d (camera %s)\n", v, native_s9_camera_on ? "on" : "off");
  return 0;
}
// debug.s9clock: a read runs on each CPU in turn for 0.2 ms and logs the clock it really has, by its cycle counter, beside the step asked for. The step
// says nothing if the hardware holds a cluster back by itself, and 0x704 never shows that here.
int s9clockSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  if (proc_suser(current_proc())) return EPERM;   // it holds each CPU with interrupts off
  int v = 0;
  if (req->oldptr && !req->newptr) {
    unsigned mhz[8] = {};
    const uint64_t hz = ({ uint64_t f; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f)); f; });
    for (unsigned i = 0; i < 8 && i < real_ncpus; i++) {
      if (!processor_array[i]) continue;
      struct processor *const was = thread_bind(processor_array[i]);
      thread_block(THREAD_CONTINUE_NULL);
      const boolean_t on = ml_set_interrupts_enabled(false);
      uint64_t control, enabled, filter, c0, c1, t0, t1;
      __asm__ volatile("mrs %0, pmcr_el0\n\tmrs %1, pmcntenset_el0\n\tmrs %2, pmccfiltr_el0" : "=r"(control), "=r"(enabled), "=r"(filter));
      __asm__ volatile("msr pmccfiltr_el0, %0\n\tmsr pmcntenset_el0, %1\n\tmsr pmcr_el0, %2\n\tisb" ::"r"(1ull << 27), "r"(1ull << 31), "r"(control | 1u << 6 | 1));
      __asm__ volatile("isb\n\tmrs %0, cntvct_el0\n\tmrs %1, pmccntr_el0" : "=r"(t0), "=r"(c0));
      do __asm__ volatile("isb\n\tmrs %0, cntvct_el0\n\tmrs %1, pmccntr_el0" : "=r"(t1), "=r"(c1));
      while (t1 - t0 < hz / 5000);
      if (!(enabled >> 31 & 1)) __asm__ volatile("msr pmcntenclr_el0, %0" ::"r"(1ull << 31));
      __asm__ volatile("msr pmccfiltr_el0, %0\n\tmsr pmcr_el0, %1\n\tisb" ::"r"(filter), "r"(control));
      ml_set_interrupts_enabled(on);
      thread_bind(was);
      mhz[i] = unsigned((c1 - c0) * (hz / 1000) / (t1 - t0) / 1000);
    }
    thread_block(THREAD_CONTINUE_NULL);
    IOLog("s9clock: %u %u %u %u of %u, %u %u %u %u of %u MHz\n", mhz[0], mhz[1], mhz[2], mhz[3], gDom[0].steps ? gDom[0].mhz[gDom[0].step] : 0, mhz[4],
          mhz[5], mhz[6], mhz[7], gDom[1].steps ? gDom[1].mhz[gDom[1].step] : 0);
    v = int(mhz[4]);
  }
  return SYSCTL_OUT(req, &v, sizeof v);
}
// The chip's own limiter, LMh. Left alone it halves single cores' clocks at about 70 C (cam74), below our own trip, which lowers a cluster step by step. Linux
// gives it 95 C on this SoC (sdm845.dtsi: arm 65, low 94.5, high 95). The owner agreed to that on 2026-12-31; we take 80: a recording stays below it, and
// with 95 the start of iOS reached 84 C (cam76) before our own trip at 75 C, which acts step by step, had caught it.
// s9lmh=<C>, 60 to 95, 0 leaves it alone; debug.s9lmh sets it while running (a restart brings the firmware's own back).
extern "C" int64_t s9_lmh_set(unsigned cluster, uint32_t function, uint32_t which, uint32_t value), s9_lmh_profile(unsigned profile);   // Sdm845Slpi.cpp
int gLmh;
void lmhSet(int c)
{
  if (c < 60 || c > 95) return;
  int64_t e[2][3];
  if (!gLmh) {   // once, in Linux's order: its current, reliability, battery and heat functions on, then profile 1
    static const uint32_t functions[] = {0x43524e54, 0x52454c00, 0x42434c00, 0x54484d4c};
    int64_t on[2][4];
    for (unsigned d = 0; d < 2; d++)
      for (unsigned i = 0; i < 4; i++) on[d][i] = s9_lmh_set(d, functions[i], 0x454e424c, 1);
    const int64_t profile = s9_lmh_profile(1);
    IOLog("s9therm: LMh on: %lld %lld %lld %lld, %lld %lld %lld %lld; profile 1: %lld\n", on[0][0], on[0][1], on[0][2], on[0][3], on[1][0], on[1][1],
          on[1][2], on[1][3], profile);
  }
  for (unsigned d = 0; d < 2; d++) {
    e[d][0] = s9_lmh_set(d, 0x54484d4c, 0x41524d00, c > 65 ? 65000 : uint32_t(c - 1) * 1000);
    e[d][1] = s9_lmh_set(d, 0x54484d4c, 0x48494748, uint32_t(c) * 1000);
    e[d][2] = s9_lmh_set(d, 0x54484d4c, 0x4c4f5700, uint32_t(c) * 1000 - 500);
  }
  gLmh = c;
  IOLog("s9therm: the chip's own limit (LMh) at %d C: %lld %lld %lld, %lld %lld %lld\n", c, e[0][0], e[0][1], e[0][2], e[1][0], e[1][1], e[1][2]);
}
int s9lmhSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  int v = gLmh;
  const int e = SYSCTL_OUT(req, &v, sizeof v);
  if (e || !req->newptr) return e;
  if (req->newlen != sizeof v) return EINVAL;
  const int in = SYSCTL_IN(req, &v, sizeof v);
  if (in) return in;
  if (v < 60 || v > 95) return EINVAL;
  lmhSet(v);
  return 0;
}
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9lmh, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9lmhSysctl, "I",
  "the chip's own heat limit in C, 60 to 95; 0: the firmware's");
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9clock, CTLTYPE_INT | CTLFLAG_RD | CTLFLAG_LOCKED, nullptr, 0, s9clockSysctl, "I",
  "measure each CPU's real clock now and log it; CPU 4's in MHz");
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9camlimit, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9camLimitSysctl, "I",
  "the camera limit, LLBBG: little and big cores in 100 MHz, the GPU's level; 0 none");
namespace {

void thermThread(void *, wait_result_t)
{
  int trip = 75, gov = 1, govMs = int(kTickMs);
  PE_parse_boot_argn("s9therm", &trip, sizeof trip);
  PE_parse_boot_argn("s9cpugov", &gov, sizeof gov);
  // s9govms=<ms> (A1): the governor decides every that many ms (a multiple of the 100 ms tick), not every tick
  int govFast = PE_parse_boot_argn("s9govms", &govMs, sizeof govMs) ? 0 : 1;
  PE_parse_boot_argn("s9govfast", &govFast, sizeof govFast);
  if (govFast) gTopAt = 600;
  const unsigned lowerAfter = govFast ? 1000 / kTickMs : 3;
  const unsigned govEvery = govMs > int(kTickMs) ? unsigned(govMs) / kTickMs : 1;
  // s9govdwell=<ms> (2026-12-02): the governor changes a cluster's step at most once that often (the cap still acts at once);
  // s9govlog=<n>: the first n governor changes as "s9gov:" lines
  int dwellMs = 0, govLog = 0;
  PE_parse_boot_argn("s9govdwell", &dwellMs, sizeof dwellMs);
  PE_parse_boot_argn("s9govlog", &govLog, sizeof govLog);
  int boostMs = 0;
  PE_parse_boot_argn("s9cpuboost", &boostMs, sizeof boostMs);
  if (!&native_legacy_swapstat) boostMs = 0;
  uint32_t lastTouch = &native_s9_touch_reports ? native_s9_touch_reports : 0;
  const int tripD = trip * 10, critD = tripD + 100, clearD = tripD - 50;
  gTs[0].tm = mapRange(0xc263000, 0x1000, &gTs[0].map);
  gTs[1].tm = mapRange(0xc265000, 0x1000, &gTs[1].map);
  gDom[0].firstCpu = 0; gDom[0].cpus = 4;
  gDom[1].firstCpu = 4; gDom[1].cpus = 4;
  bool ok[2];
  for (unsigned d = 0; d < 2; d++) ok[d] = domainOpen(d);
  l3Open();
  gL3.step = gL3.r ? gL3.r[0x920 / 4] : 0;
  gL3Idle = gL3.step;
  PE_parse_boot_argn("s9l3gov", &gL3Gov, sizeof gL3Gov);
  PE_parse_boot_argn("s9cpubus", &gCpuBusMax, sizeof gCpuBusMax);
  if (gCpuBusMax > 5) gCpuBusMax = 5;
  if (!gL3.r || !(gL3.r[0] & 1) || !gL3.steps) gL3Gov = 0;
  IOLog("s9therm: L3 %s the big cluster (idle step %u), bus level %d for busy CPUs\n", gL3Gov ? "follows" : "does not follow", gL3Idle, gCpuBusMax);
  IOLog("s9therm: trip %d C (all to the bottom at %d C, back up below %d C), load governor %s every %u ms, top %u/%u MHz, %u CPUs, "
        "tick %u ms, hz tick %u\n", trip, critD / 10, clearD / 10, gov ? "on" : "off", govEvery * kTickMs, gDom[0].mhz[gDom[0].top],
        gDom[1].mhz[gDom[1].top], real_ncpus, kTickMs, hz_tick_interval);
  IOLog("s9therm: governor floor %u/%u MHz, dwell %d ms, logging %d changes, frame boost %d ms\n", gDom[0].mhz[gDom[0].floor],
        gDom[1].mhz[gDom[1].floor], dwellMs, govLog, boostMs);
  if (!ok[0] || !ok[1] || !gTs[0].tm) {
    IOLog("s9therm: not running (domains %d/%d, tsens %d)\n", ok[0], ok[1], gTs[0].tm != nullptr);
    return;
  }
  sysctl_register_oid(&sysctl__debug_s9mem);
  int camLimit = int(native_s9_camera_limit);
  PE_parse_boot_argn("s9camlimit", &camLimit, sizeof camLimit);
  native_s9_camera_limit = camLimit > 0 && camLimit < 100000 ? uint32_t(camLimit) : 0;
  sysctl_register_oid(&sysctl__debug_s9camlimit);
  sysctl_register_oid(&sysctl__debug_s9clock);
  sysctl_register_oid(&sysctl__debug_s9lmh);
  int lmh = 80;
  PE_parse_boot_argn("s9lmh", &lmh, sizeof lmh);
  boxOpen();
  const uint64_t start = mach_absolute_time();
  gThermStart = start;
  uint64_t lastReport = 0, tick = 0, lastAt = start;
  int hotMaxReport = -2730;
  uint32_t lastSwaps = boostMs > 0 ? native_legacy_swapstat[0] : 0;
  uint64_t boostUntilMs = 0;
  // Swaps in each of the last kSwapTicks ticks: a small, steady redraw (the Clock icon's second hand, 10 a second on the home
  // screen) must not hold the top clocks, as it did until 2026-12-19 (wake5: both clusters at the top for 11 minutes).
  constexpr unsigned kSwapTicks = 2000 / kTickMs, kSwapMin = 28;   // 14 a second over 2 s
  uint8_t swapHist[kSwapTicks] = {};
  uint64_t drawingSinceMs = 0, lastSwapMs = 0;
  for (;; tick++) {
    native_s9_dark_check();
    s9DarkSleep(kDarkClocks, kTickMs, 3 * kTickMs);
    const uint64_t now = mach_absolute_time();
    uint64_t ns = 0, dtNs = 0;
    absolutetime_to_nanoseconds(now - start, &ns);
    absolutetime_to_nanoseconds(now - lastAt, &dtNs);
    lastAt = now;
    const uint64_t s = ns / 1000000000ULL, dtMs = dtNs / 1000000ULL;

    int hot = -2730;
    for (unsigned n = 1; n <= 10; n++) { const int t = sensor(0, n); if (t > hot) hot = t; }
    if (hot > hotMaxReport) hotMaxReport = hot;
    // Before any IOLog of this tick: a silent console blocks IOLog (root45), and the box should run up to that point
    boxRecord(ns / 1000000ULL, hot);
    boxPoll();
    native_wdog_rescue();

    // The thermal limit, every 500 ms
    if (hot > -2000 && tick % 5 == 0) {
      Domain &big = gDom[1], &little = gDom[0];
      const unsigned oldBig = big.cap, oldLittle = little.cap;
      if (hot >= critD) {
        big.cap = 0;
        little.cap = 0;
      } else if (hot >= tripD) {
        if (big.cap > 0) big.cap--;
        else if (little.cap > 0) little.cap--;
      } else if (hot < clearD && tick % 10 == 0) {
        if (little.cap < little.top) little.cap++;
        else if (big.cap < big.top) big.cap++;
      }
      if (big.cap != oldBig || little.cap != oldLittle) {
        char h[12];
        fmt(hot, h, sizeof h);
        IOLog("s9therm: %llu s: cpu %s C: cap little %u MHz, big %u MHz\n", s, h, little.mhz[little.cap], big.mhz[big.cap]);
      }
    }

    const bool decide = tick % govEvery == 0;
    if (gov && decide) loadSample(now);
    const uint64_t nowMs = ns / 1000000ULL;
    if (boostMs > 0) {
      const uint32_t swaps = native_legacy_swapstat[0];
      const uint32_t fresh = swaps - lastSwaps;
      lastSwaps = swaps;
      swapHist[tick % kSwapTicks] = uint8_t(fresh > 255 ? 255 : fresh);
      if (fresh) {
        if (!lastSwapMs || nowMs - lastSwapMs > 500) drawingSinceMs = nowMs;   // drawing starts after a pause: boost at once
        lastSwapMs = nowMs;
        unsigned sum = 0, burst = 0;
        for (unsigned n = 0; n < kSwapTicks; n++) sum += swapHist[n];
        for (unsigned n = 0; n < 3; n++) burst += swapHist[(tick + kSwapTicks - n) % kSwapTicks];
        if (nowMs - drawingSinceMs < 2000 || sum >= kSwapMin || burst >= 5) boostUntilMs = nowMs + uint64_t(boostMs);
      }
    }
    if (&native_s9_touch_reports && native_s9_touch_reports != lastTouch) {
      lastTouch = native_s9_touch_reports;
      if (boostUntilMs < nowMs + 500) boostUntilMs = nowMs + 500;
    }
    const bool boosting = nowMs < boostUntilMs;
    const uint32_t camLimitNow = native_s9_camera_on && native_s9_camera_on != 3 ? native_s9_camera_limit : 0;   // 3: Camera changes its mode, for a second
    for (unsigned d = 0; d < 2; d++) {
      Domain &dom = gDom[d];
      unsigned want = !gov || (gMemFollow & 4) ? dom.top : decide ? govern(dom) : dom.step;
      if (gov && boosting) {
        want = dom.top;
        dom.lowerAsks = 0;
        dom.boostMs += dtMs;
      }
      unsigned cap = dom.cap;
      if (camLimitNow) {
        unsigned mhzMax = (d ? camLimitNow / 10 % 100 : camLimitNow / 1000) * 100;
        if (d && native_s9_camera_on == 2 && mhzMax < kRecordingMhz) mhzMax = kRecordingMhz;
        while (cap > 0 && dom.mhz[cap] > mhzMax) cap--;
      }
      if (want > cap) want = cap;
      const bool capForced = want < dom.step && dom.step > cap;
      // The load lowers a step only after 3 decisions (10 with s9govfast) in a row asking for less; the cap lowers it at once. (Until 2026-12-02 this
      // counted ticks, and a tick with no decision reset it, so with s9govms above 100 the governor never lowered: a-gov2's
      // 0 changes.)
      if (decide && !capForced) {
        if (want < dom.step) {
          if (++dom.lowerAsks < lowerAfter) want = dom.step;
          else dom.lowerAsks = 0;
        } else {
          dom.lowerAsks = 0;
        }
      }
      // s9govdwell: no governor change sooner than that after the last one
      if (want != dom.step && !capForced && dwellMs > 0 && dom.lastChangeMs && nowMs - dom.lastChangeMs < uint64_t(dwellMs))
        want = dom.step;
      if (want != dom.step) {
        if (govLog > 0) {
          govLog--;
          IOLog("s9gov: %llu ms: d%u %u -> %u MHz (busiest %d%%, cap %u)%s\n", nowMs, d, dom.mhz[dom.step], dom.mhz[want],
                dom.lastBusiest < 0 ? -1 : dom.lastBusiest / 10, dom.mhz[dom.cap], capForced ? " (cap)" : "");
        }
        dom.lastChangeMs = nowMs;
      }
      setStep(dom, want);
      // The frequency LMh lets it run at: the lower of the step and the current vote
      unsigned mhz = dom.mhz[dom.step];
      const unsigned vote = (dom.r[0x704 / 4] & 0x3ff) * 192 / 10;
      if (vote && vote < mhz) mhz = vote;
      dom.mhzMs += uint64_t(mhz) * dtMs;
      dom.ms += dtMs;
      if (dom.cap < dom.top) dom.cappedMs += dtMs;
    }

    memoryFollow(gDom[1].mhz[gDom[1].step] >= 1500);

    if (lmh && s >= 45) {   // after the boot's own calls to TrustZone
      lmhSet(lmh);
      lmh = 0;
    }
    if (s >= lastReport + 10) {
      lastReport = s;
      IOLog("s9therm: %llu s: L3 step %u %u MHz, %u changes, cpu bus %u\n", s, gL3.step, gL3.steps ? gL3.mhz[gL3.step] : 0, gL3Changes, native_s9_cpu_bus);
      gL3Changes = 0;
      char c[10][12], hx[12];
      for (unsigned n = 0; n < 10; n++) fmt(sensor(0, n + 1), c[n], sizeof c[n]);
      char g0[12], g1[12], mem[12], aoss[12];
      fmt(sensor(0, 11), g0, sizeof g0); fmt(sensor(0, 12), g1, sizeof g1);
      fmt(sensor(1, 2), mem, sizeof mem); fmt(sensor(0, 0), aoss, sizeof aoss);
      fmt(hotMaxReport, hx, sizeof hx);
      IOLog("s9therm: %llu s: cpu0-3 %s %s %s %s cl0 %s, cpu4-7 %s %s %s %s cl1 %s, max %s, gpu %s/%s, mem %s, aoss %s C\n", s,
            c[0], c[1], c[2], c[3], c[4], c[6], c[7], c[8], c[9], c[5], hx, g0, g1, mem, aoss);
      for (unsigned d = 0; d < 2; d++) {
        Domain &dom = gDom[d];
        IOLog("s9therm: %llu s: d%u step %u %u MHz (cap %u, vote %u), avg %llu MHz, busiest %llu%%, %u changes, capped %llu s, "
              "boost %llu ms\n", s, d, dom.step, dom.mhz[dom.step], dom.mhz[dom.cap], (dom.r[0x704 / 4] & 0x3ff) * 192 / 10,
              dom.ms ? dom.mhzMs / dom.ms : 0, dom.busyMax / 10, dom.changes, dom.cappedMs / 1000, dom.boostMs);
        dom.mhzMs = dom.ms = dom.busyMax = dom.boostMs = 0;
        dom.changes = 0;
      }
      hotMaxReport = -2730;
    }
  }
}
}  // namespace

// The step this thread last wrote for a CPU's cluster, in MHz; 0 before it opened that domain (or with s9therm=0, when the
// clusters stay where cpuFreq put them). Safe from interrupt context: two word reads.
extern "C" unsigned native_s9_therm_cpu_mhz(unsigned cpu)
{
  const Domain &dom = gDom[cpu >= 4 ? 1 : 0];
  const unsigned steps = dom.steps, step = dom.step;
  return steps && step < steps ? dom.mhz[step] : 0;
}

// For s9memtest: hold the L3 at a step (-1: let go), and its number of steps
extern "C" unsigned native_s9_l3_force(int step)
{
  gL3Force = step;
  if (step >= 0) l3Step(unsigned(step));
  return gL3.steps;
}

extern "C" void native_s9_therm_start(void)
{
  int trip = 75;
  if (PE_parse_boot_argn("s9therm", &trip, sizeof trip) && trip <= 0) {
    IOLog("s9therm: off (s9therm=%d)\n", trip);
    return;
  }
  thread_t thread = nullptr;
  if (kernel_thread_start(thermThread, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
}
