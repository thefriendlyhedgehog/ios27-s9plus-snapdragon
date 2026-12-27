// SPDX-License-Identifier: BSD-2-Clause-Patent
// Panel brightness for the Galaxy S9+ (star2qlte), on by default (s9backlight=0: off; 2: also a klog line each minute), started by Sdm845BacklightProbe.cpp. Adapted from
// UniXNU-sheng's package/AppleARMBacklight.cpp (ShengBacklight): everything CoreBrightness sees (IODisplayParameters, the nits range and
// calibration, setProperties, fades on the service's own work loop, answering IOObjectConformsTo for AppleARMBacklight) is sheng's; the
// hardware side is new. sheng drives two KTZ8866 LED drivers over I2C. The S9+'s S6E3HA8 AMOLED takes the standard DCS brightness
// registers over DSI instead: m4-ios27-dsi6 (2026-12-13) wrote 0x53 = 0x20 (brightness control on) and 0x51 = 0x03ff and read both back
// through 0x54 and 0x52. Samsung's own driver dims through gamma/AID/ELVSS tables; whether 0x51 changes what the panel shows still needs
// someone to look (HANDOFF-ios27-usable.md, "Brightness").
//
// DSI0's command DMA as LegacyDisplayProbe.cpp's s9DsiRead uses it: polled (no interrupt is enabled), BLOCK_DMA_WITHIN_FRAME set around
// each transfer so it waits for MDP's frame, and the command page at 0x9f7ff000, the splash region's last page (reserved, past the frame,
// below 4 GiB; the display SMMU bank keeps 0x80000000-0xffffffff identical). A transfer takes about 20 us, so the work loop does it at once.
//
// The class cannot be called AppleARMBacklight: AppleARMPlatform already defines that class (sheng int-229). CoreBrightness (backboardd)
// looks for a backlight service with backlight-control = true that conforms to AppleARMBacklight, reads min and max from
// IODisplayParameters brightness and sets {brightness, FadePeriod (16.16 s)} through setProperties; iOS 27 reads a nits range and sets
// brightness-nits (signed 16.16) instead, and ramps by itself. backboardd's sandbox refuses FadePeriod here, so the service carries
// NativeSandboxGrantProcess = backboardd (patches/xnu-12377/zzwb-native-sandbox-grant-set-properties.patch, in this profile's series).
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOPlatformExpert.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSSymbol.h>
#include <pexpert/pexpert.h>
#include <kern/clock.h>
#include <sys/sysctl.h>

// [0] stage (1 mapped, 2 panel set up, 3 published, 4 published as AppleARMBacklight; negative: the step that failed), [1] brightness
// requests, [2] last level written, [3] 0x52 read back after setup, [4] 0x52 read back after the last fade, [5] transfer errors,
// [6] INTR_CTRL after the last failed transfer, [9] last error, [15] transfers done
extern "C" {extern volatile int32_t native_backlight_stats[16];}
// The last brightness asked for: [0] level, [1] fade in milliseconds; [2] request timer runs, [3] fades begun from a request.
extern "C" {volatile int32_t native_backlight_request[6];}
// The display refresh tick's event count (LegacyDisplayProbe.cpp: armed, sent, idle stop, late, started, refresh reported, all counted).
// CoreBrightness fades on a CADisplayLink in backboardd, which needs that tick (boot-arg vsync=); s9backlight=2 logs it each minute.
extern "C" {extern volatile uint32_t native_legacy_vsync_count __attribute__((weak_import));}

// Sleep, first step (2026-12-14). Cross-core SGIs don't arrive on this phone, so s9-ipi-poll.patch wakes every idle core each
// s9ipipoll= microseconds (1000 in every entry) to look for signals: ~8000 wakeups a second with nothing to do, screen on or off.
// iOS's display-off reaches the kernel as a brightness request of 0 (light9: "asked 0"), and wake as one above 0. With
// s9ipipoll-dark=<us>, idle cores poll at that interval while the screen is dark and at s9ipipoll's again once it lights; a
// cross-core signal then waits up to that long, which nothing on a dark screen notices. 0 or absent changes nothing.
// Each change logs "s9sleep:" with the idle pops capped per second since the last one, the measure of the wakeups saved.
// native_screen_dark: [0] dark now, [1] times darkened, [2] times lit again, [3] the dark interval in microseconds.
extern "C" {extern uint64_t s9_ipi_poll_ticks; extern uint32_t s9_ipi_poll_capped;}
extern "C" {volatile uint32_t native_screen_dark[4];}
static uint64_t gPollLit, gDarkSince, gCappedSince;
// What S9Dark.h describes. Two words, written by the brightness request, the buttons, the thermal thread and debug.s9dark; each works the
// result out afresh, so a lost race lasts until the thermal thread's next tick.
#include "S9Dark.h"
extern "C" {volatile uint32_t native_s9_dark; extern unsigned int s9_sched_dark;}
static uint32_t gDarkAllowed = kDarkAll;
static volatile bool gDarkScreen;
static volatile uint64_t gDarkHoldoff;
static void darkApply() {
    const uint32_t want = gDarkScreen && mach_absolute_time() >= gDarkHoldoff ? gDarkAllowed : 0;
    const uint32_t was = __atomic_exchange_n(&native_s9_dark, want, __ATOMIC_SEQ_CST);
    if (was == want) return;
    s9_sched_dark = (want & kDarkCores) != 0;
    thread_wakeup_prim((event_t)&native_s9_dark, FALSE, THREAD_AWAKENED);
    IOLog("s9dark: %#x -> %#x\n", was, want);
}
extern "C" void native_s9_dark_check(void) {darkApply();}
extern "C" void native_s9_dark_press(void) {
    uint64_t ten;
    nanoseconds_to_absolutetime(10 * NSEC_PER_SEC, &ten);
    gDarkHoldoff = mach_absolute_time() + ten;
    darkApply();
}
static int s9darkSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    int v = (int)gDarkAllowed;
    const int e = SYSCTL_OUT(req, &v, sizeof v);
    if (e || !req->newptr) return e;
    if (req->newlen != sizeof v) return EINVAL;
    const int in = SYSCTL_IN(req, &v, sizeof v);
    if (in) return in;
    if (v < 0 || v > 31) return EINVAL;
    gDarkAllowed = (uint32_t)v;
    darkApply();
    return 0;
}
SYSCTL_DECL(_debug);
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9dark, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9darkSysctl, "I",
                  "what runs less while the screen is dark: 1 small cores, 2 clocks, 4 polls, 8 Wi-Fi sleep, 16 deeper Wi-Fi sleep");
static void screenDark(bool dark) {
    gDarkScreen = dark;
    darkApply();
    uint32_t us = 0;
    if (!PE_parse_boot_argn("s9ipipoll-dark", &us, sizeof us) || !us || !s9_ipi_poll_ticks) return;
    if (dark == (native_screen_dark[0] != 0)) return;
    if (!gPollLit) gPollLit = s9_ipi_poll_ticks;
    uint64_t now = mach_absolute_time(), darkTicks, elapsed;
    nanoseconds_to_absolutetime((uint64_t)us * 1000, &darkTicks);
    absolutetime_to_nanoseconds(now - gDarkSince, &elapsed);
    const uint32_t capped = __atomic_load_n(&s9_ipi_poll_capped, __ATOMIC_RELAXED);
    const uint64_t rate = gDarkSince && elapsed ? (uint64_t)(capped - (uint32_t)gCappedSince) * 1000000000ull / elapsed : 0;
    __atomic_store_n(&s9_ipi_poll_ticks, dark ? darkTicks : gPollLit, __ATOMIC_RELAXED);
    native_screen_dark[0] = dark;
    native_screen_dark[dark ? 1 : 2] = native_screen_dark[dark ? 1 : 2] + 1;
    native_screen_dark[3] = us;
    IOLog("s9sleep: screen %s: idle poll %u us; %llu idle pops capped a second over the last %llu s (%s)\n", dark ? "dark" : "lit",
          dark ? us : 0, rate, elapsed / 1000000000ull, dark ? "lit" : "dark");
    gDarkSince = now;
    gCappedSince = capped;
}
static uint32_t vsyncCount() {return &native_legacy_vsync_count ? native_legacy_vsync_count : 0xffffffffu;}

namespace {
constexpr uint64_t kDsi0 = 0x0ae94000, kCmdPage = 0x9f7ff000;
// DSI0 (6G v2.2.1: every register 4 bytes past mainline dsi.xml's offset)
constexpr uint32_t kStatus0 = 0x08, kDmaBase = 0x48, kDmaLen = 0x4c, kAckErr = 0x68, kRdbk0 = 0x6c, kTrigCtrl = 0x84, kTrigDma = 0x90,
                   kIntrCtrl = 0x110, kRdbkCtrl = 0x1d4;
// CoreBrightness's range. The top level stands for kMaxNits: the panel's luminance is not measured, so these set the slider's scale, not
// an absolute brightness. kMidNits is CoreBrightness's own default.
constexpr uint32_t kMinNits = 2, kMidNits = 140, kMaxNits = 500;
constexpr uint32_t kMaxLevel = 1023, kStepMs = 16;

struct Window {IOMemoryMap *map; uintptr_t va;};
Window gDsi, gPage;
IOLock *gDsiLock;
bool gStreamOff;             // stream(false) stopped the frames; a command must not wait for one then
// The newest brightness asked for: goal << 16 | fade milliseconds, with bit 63 set while the work loop has not taken it.
volatile uint64_t gRequest;

bool mapWindow(Window &w, uint64_t base, uint64_t size) {
    IODeviceMemory *range = IODeviceMemory::withRange(base, size);
    w.map = range ? range->map(kIOMapInhibitCache) : nullptr;
    if (range) range->release();
    w.va = w.map ? w.map->getVirtualAddress() : 0;
    return w.va != 0;
}
uint32_t rd(uint32_t reg) {return *reinterpret_cast<volatile uint32_t *>(gDsi.va + reg);}
void wr(uint32_t reg, uint32_t value) {*reinterpret_cast<volatile uint32_t *>(gDsi.va + reg) = value; __asm__ volatile("dsb sy" ::: "memory");}
void fail(int step, int error) {native_backlight_stats[9] = error; native_backlight_stats[0] = -step;}
void bump(int index) {native_backlight_stats[index] = native_backlight_stats[index] + 1;}

// One command packet (MSM order: header[1], header[2], header[0], flags 0x80 last | 0x40 long | 0x20 read; then a long packet's
// payload, padded with 0xff to 4 bytes), sent and waited for. Returns false if DMA done did not come within 20 ms.
bool dsiSend(uint8_t type, const uint8_t *payload, unsigned count, bool read) {
    volatile uint8_t *cmd = reinterpret_cast<volatile uint8_t *>(gPage.va);
    const bool isLong = type == 0x39 || type == 0x29 || type == 0x0a;
    unsigned length = 4;
    IOLockLock(gDsiLock);
    if (isLong) {
        cmd[0] = (uint8_t)count; cmd[1] = 0; cmd[2] = type; cmd[3] = 0xc0;
        length += (count + 3) & ~3u;
        for (unsigned i = 0; i + 4 < length; ++i) cmd[4 + i] = i < count ? payload[i] : 0xff;
    } else {
        cmd[0] = count > 0 ? payload[0] : 0; cmd[1] = count > 1 ? payload[1] : 0; cmd[2] = type; cmd[3] = read ? 0xa0 : 0x80;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    const uint32_t trig = rd(kTrigCtrl);
    if (!gStreamOff) wr(kTrigCtrl, trig | 1u << 12);              // BLOCK_DMA_WITHIN_FRAME
    if (read) {wr(kRdbkCtrl, 1); wr(kRdbkCtrl, 0);}
    wr(kIntrCtrl, (rd(kIntrCtrl) & 0xaaaaaaaau) | 1u);           // keep the mask bits, clear a stale CMD_DMA_DONE
    wr(kDmaBase, (uint32_t)kCmdPage); wr(kDmaLen, length); wr(kTrigDma, 1);
    bool done = false;
    for (unsigned n = 0; n < 2000 && !done; ++n) {
        if (rd(kIntrCtrl) & 1u) {wr(kIntrCtrl, (rd(kIntrCtrl) & 0xaaaaaaaau) | 1u); done = true;}
        else IODelay(10);
    }
    if (!done) {bump(5); native_backlight_stats[6] = (int32_t)rd(kIntrCtrl);}
    wr(kTrigCtrl, trig);
    IOLockUnlock(gDsiLock);
    if (done) bump(15);
    return done;
}
// The lowest level the panel is given (2026-12-22): at 8, and in fades through the lowest levels, it shows white with green in the middle (seen
// by the user), and after that its light stays off until its power is cut. debug.s9panel's "m" can change it.
uint32_t gLowest = 64;
// How the level reaches the panel (2026-12-22). 0x51 alone scales the picture while the panel's supplies and row timing stay at full brightness,
// and at low levels black turned white and green (photo by the user, at 64). Samsung's driver leaves 0x51 alone and shortens the time each row is
// lit (AID, register 0xb1: 0x00c brightest to 0xb74 at 2 nits; `samsung,pac_aid_subdivision_tx_cmds_revA`), then latches it with 0xf7 0x03.
// That is the default here; s9backlight-aid=0, or debug.s9panel "d 0", goes back to 0x51.
int gAid = -1;
bool aidOn() {
    if (gAid < 0) {uint32_t on = 1; gAid = PE_parse_boot_argn("s9backlight-aid", &on, sizeof on) ? on != 0 : 1;}
    return gAid != 0;
}
bool writeAid(uint32_t level) {
    enum {kLines = 2984, kFewest = 52, kMost = kLines - 0x00c};    // kLines - kFewest = 0xb74
    uint32_t lit = level * kMost / kMaxLevel;
    if (lit < kFewest) lit = kFewest;
    const uint32_t dark = kLines - lit;
    const uint8_t open[] = {0xf0, 0x5a, 0x5a}, aid[] = {0xb1, (uint8_t)(dark >> 8), (uint8_t)dark}, latch[] = {0xf7, 0x03}, close[] = {0xf0, 0xa5, 0xa5};
    const bool ok = dsiSend(0x29, open, 3, false) && dsiSend(0x29, aid, 3, false) && dsiSend(0x29, latch, 2, false);
    return dsiSend(0x29, close, 3, false) && ok;
}
bool writeLevel(uint32_t level) {
    if (level < gLowest) level = gLowest;
    if (aidOn()) {
        const bool ok = writeAid(level);
        if (ok) native_backlight_stats[2] = (int32_t)level;
        return ok;
    }
    const uint8_t bytes[] = {0x51, (uint8_t)(level >> 8), (uint8_t)level};
    const bool ok = dsiSend(0x39, bytes, 3, false);
    if (ok) native_backlight_stats[2] = (int32_t)level;
    return ok;
}
// s9dispoff=1 (2026-12-14): iOS's display-off only fades the brightness to 0; the panel itself stays on, and after many minutes at
// 0 it showed a white and green blur over a black frame (sleep2, seen by the user). At the end of a fade to 0 the panel gets DCS
// SET_DISPLAY_OFF (0x28), and before the next level above 0 SET_DISPLAY_ON (0x29). The DSI link and the frames go on as before.
// native_backlight_stats[10]: display offs sent, [11] display ons sent.
// s9dispoff=2 (2026-12-14, after tone25): display off alone left the panel lit inside; asleep, it showed a blinding white and
// green screen and the phone got hot (seen by the user). So the panel also goes into sleep (DCS 0x10) behind level-1 test key
// 0x9f, as the S9 tree's panel off command (28, 9f a5 a5, 10, 180 ms, 9f 5a 5a) and mainline's s6e3ha8 disable; and wakes
// with sleep out (0x11, 120 ms) and display on (0x29). The panel stays powered, so its registers are kept and no init is
// replayed. Its power mode (DCS 0x0a: bit 4 sleep out, bit 2 display on) is read back and logged after each.
static bool gPanelOff;
// s9dispoff=3 (2026-12-16, after the user's eye check of 2: "black onscreen mostly with minor flashes of soft light"): the panel takes
// frames while asleep. sleep10 found no INTF timing engine on (INTF0-3 at 0xae6b000: TIMING_ENGINE_EN 0, frame counts 0), so the panel
// runs in command mode, and the firmware's pingpong autorefresh pushes the frame on every TE (why a flush latches with no start). Mainline
// (dpu_encoder_phys_cmd) turns autorefresh off before the panel goes off. Here the commands are sent first (BLOCK_DMA_WITHIN_FRAME waits
// for a frame), so autorefresh stops after sleep in and comes back, with the value it had, before sleep out. PINGPONG0-3 at 0xae71000
// (dpu_4_0_sdm845.h: 0x70000 from the DPU block at 0xae01000), 0x800 apart: AUTOREFRESH_CONFIG +0x030 (bit 31 on, low 16 the frame
// count), LINE_COUNT +0x02c. (sleep9 mapped the INTFs 0x1000 short, 0xae6a000, and the phone reset at the first dark.)
static Window gPp;
static uint32_t gAutoRefresh[4];    // each pingpong's AUTOREFRESH_CONFIG when the stream stopped (bit 31: it was on)
static volatile uint32_t &ppReg(unsigned i, uint32_t off) {return *reinterpret_cast<volatile uint32_t *>(gPp.va + i * 0x800 + off);}
static void stream(bool on) {
    if (!gPp.va && !mapWindow(gPp, 0x0ae71000, 0x2000)) {IOLog("s9backlight: no pingpong mapping\n"); return;}
    uint32_t now[4], lines[4];
    for (unsigned i = 0; i < 4; ++i) now[i] = ppReg(i, 0x30);
    if (!on) {
        bool any = false;
        for (unsigned i = 0; i < 4; ++i) {gAutoRefresh[i] = now[i]; if (now[i] & 1u << 31) {ppReg(i, 0x30) = 0; any = true;}}
        __asm__ volatile("dsb sy" ::: "memory");
        gStreamOff = any;
    } else {
        for (unsigned i = 0; i < 4; ++i) if (gAutoRefresh[i] & 1u << 31) ppReg(i, 0x30) = gAutoRefresh[i];
        __asm__ volatile("dsb sy" ::: "memory");
        gStreamOff = false;
    }
    IOSleep(40);
    for (unsigned i = 0; i < 4; ++i) lines[i] = ppReg(i, 0x2c);
    IOLog("s9backlight: stream %s: autorefresh %#x %#x %#x %#x (saved %#x %#x %#x %#x); line counts %u %u %u %u\n", on ? "on" : "off",
          ppReg(0, 0x30), ppReg(1, 0x30), ppReg(2, 0x30), ppReg(3, 0x30), gAutoRefresh[0], gAutoRefresh[1], gAutoRefresh[2],
          gAutoRefresh[3], lines[0], lines[1], lines[2], lines[3]);
}
// s9dispoff=, or what debug.s9panel's "m" set instead
static uint32_t gModeSet, gInitFlags = 11;
static uint32_t dispMode() {
    uint32_t want = 0;
    if (gModeSet) return gModeSet;
    return PE_parse_boot_argn("s9dispoff", &want, sizeof want) ? want : 0;
}
static bool streamControl() {return dispMode() == 3 || dispMode() == 5;}
static int32_t powerMode() {
    const uint8_t reg[] = {0x0a, 0x00};
    if (!dsiSend(0x06, reg, 2, true)) return -1;
    const uint32_t rdbk = rd(kRdbk0);
    return (int32_t)rdbk;
}
// 0x51 at the top; brightness control (0x53 bit 5) only when 0x51 does the dimming
static bool brightnessControl() {
    const uint8_t returnSize[] = {0x02, 0x00}, top[] = {0x51, 0x03, 0xff}, control[] = {0x53, (uint8_t)(aidOn() ? 0x00 : 0x20)};
    bool ok = dsiSend(0x37, returnSize, 2, false);
    if (aidOn()) ok = dsiSend(0x39, top, 3, false) && ok;
    return dsiSend(0x15, control, 2, false) && ok;
}
static void shortCutoff();
static bool lightUp(const char *after);
static bool panelSleep(bool on) {
    if (on) shortCutoff();
    const uint8_t keyOn[] = {0x9f, 0xa5, 0xa5}, keyOff[] = {0x9f, 0x5a, 0x5a};
    const uint8_t first[] = {(uint8_t)(on ? 0x11 : 0x28)}, second[] = {(uint8_t)(on ? 0x29 : 0x10)};
    if (on && gStreamOff) stream(true);
    bool ok = dsiSend(0x39, keyOn, 3, false) && dsiSend(0x05, first, 1, false) && dsiSend(0x39, keyOff, 3, false);
    IOSleep(on ? 120 : 20);
    ok = ok && dsiSend(0x39, keyOn, 3, false) && dsiSend(0x05, second, 1, false) && dsiSend(0x39, keyOff, 3, false);
    IOSleep(on ? 20 : 160);
    if (ok) {gPanelOff = !on; native_backlight_stats[on ? 11 : 10] = native_backlight_stats[on ? 11 : 10] + 1;}
    const int32_t mode = powerMode();
    IOLog("s9backlight: panel %s %s (%d offs, %d ons); power mode readback %#x\n", on ? "sleep out, display on" : "display off, sleep in",
          ok ? "sent" : "failed", native_backlight_stats[10], native_backlight_stats[11], (uint32_t)mode);
    if (!on && ok && streamControl()) stream(false);
    if (on) lightUp("sleep out");
    return ok;
}
// The panel's whole start-up (2026-12-22): sleep out and display on alone leave it black with a short white flash now and then (seen by the
// user), and so do the short packets of this sequence with compression mode (07 01). It takes a compressed picture (DSC), so it also needs the
// picture parameter set (0a). Samsung's DT `mdss-dsi-on-command` with mainline's PPS and display on, as windows-s9plus/gpu/panel-s6e3ha8.xml:
// DSI type, length, payload; 0xff = wait ms.
static const uint8_t kPanelInit[] = {
    0x29, 3, 0x9f, 0xa5, 0xa5,
    0x29, 3, 0xf0, 0x5a, 0x5a,
    0x07, 2, 0x01, 0x00,
    0x29, 3, 0xf0, 0xa5, 0xa5,
    0x29, 3, 0xf0, 0x5a, 0x5a,
    0x29, 2, 0xf2, 0x13,
    0x29, 3, 0xf0, 0xa5, 0xa5,
    0x05, 2, 0x11, 0x00,
    0xff, 1, 0x0a,
    0x29, 3, 0xf0, 0x5a, 0x5a,
    0x29, 2, 0xf2, 0x13,
    0x29, 3, 0xf0, 0xa5, 0xa5,
    0x29, 3, 0xf0, 0x5a, 0x5a,
    0x29, 2, 0xb0, 0x07,
    0x29, 3, 0xf2, 0x3c, 0x10,
    0x29, 2, 0xb0, 0x0b,
    0x29, 2, 0xf2, 0x30,
    0x29, 5, 0x2a, 0x00, 0x00, 0x05, 0x9f,
    0x29, 5, 0x2b, 0x00, 0x00, 0x0b, 0x8f,
    0x29, 2, 0xba, 0x01,
    0x29, 3, 0xf0, 0xa5, 0xa5,
    0x29, 2, 0x35, 0x00,
    0x29, 3, 0xf0, 0x5a, 0x5a,
    0x29, 2, 0xed, 0x4c,
    0x29, 3, 0xf0, 0xa5, 0xa5,
    0x29, 3, 0xfc, 0x5a, 0x5a,
    0x29, 6, 0xc5, 0x0d, 0x10, 0xb4, 0x3e, 0x01,
    0x29, 3, 0xfc, 0xa5, 0xa5,
    0x29, 3, 0xf0, 0x5a, 0x5a,
    0x29, 10, 0xb9, 0x00, 0xb0, 0x81, 0x09, 0x00, 0x00, 0x00, 0x11, 0x03,
    0x29, 3, 0xf0, 0xa5, 0xa5,
    0x29, 3, 0xf0, 0x5a, 0x5a,
    0x29, 2, 0xb0, 0x03,
    0x29, 2, 0xf6, 0x43,
    0x29, 3, 0xf0, 0xa5, 0xa5,
    0x29, 3, 0xf0, 0x5a, 0x5a,
    0x29, 35, 0xca, 0x07, 0x00, 0x00, 0x00, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
        0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x00, 0x00, 0x00,
    0x29, 3, 0xb1, 0x00, 0x0c,
    0x29, 23, 0xb5, 0x19, 0xdc, 0x16, 0x01, 0x34, 0x67, 0x9a, 0xcd, 0x01, 0x22, 0x33, 0x44, 0x00, 0x00, 0x05, 0x55, 0xcc, 0x0c, 0x01,
        0x11, 0x11, 0x10,
    0x29, 3, 0xf4, 0xeb, 0x28,
    0x29, 19, 0xb8, 0x15, 0x20, 0x69, 0xe7, 0x5a, 0x06, 0x57, 0x53, 0x88, 0x59, 0x59, 0x59, 0x1d, 0x1d, 0x1d, 0x1e, 0x1e, 0x1e,
    0x29, 2, 0xf7, 0x03,
    0x29, 3, 0xf0, 0xa5, 0xa5,
    0x0a, 128, 0x11, 0x00, 0x00, 0x89, 0x30, 0x80, 0x0b, 0x90, 0x05, 0xa0, 0x00, 0x28, 0x02, 0xd0, 0x02, 0xd0, 0x02, 0x00, 0x02, 0x68,
        0x00, 0x20, 0x04, 0x6c, 0x00, 0x0a, 0x00, 0x0c, 0x02, 0x77, 0x01, 0xe9, 0x18, 0x00, 0x10, 0xf0, 0x03, 0x0c, 0x20, 0x00, 0x06,
        0x0b, 0x0b, 0x33, 0x0e, 0x1c, 0x2a, 0x38, 0x46, 0x54, 0x62, 0x69, 0x70, 0x77, 0x79, 0x7b, 0x7d, 0x7e, 0x01, 0x02, 0x01, 0x00,
        0x09, 0x40, 0x09, 0xbe, 0x19, 0xfc, 0x19, 0xfa, 0x19, 0xf8, 0x1a, 0x38, 0x1a, 0x78, 0x1a, 0xb6, 0x2a, 0xf6, 0x2b, 0x34, 0x2b,
        0x74, 0x3b, 0x74, 0x6b, 0xf4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00,
    0xff, 1, 0x1c,
    0xfe, 0,                 // the frames come back here, before display on
    0x05, 2, 0x29, 0x00,
    0x29, 3, 0x9f, 0x5a, 0x5a,
};
// flags: 1 = pulse the reset pin (TLMM 6, NORTH tile) first, 2 = no frames until just before display on, 4 = commands in low-power mode
//        8 = the panel's supplies are cut on sleep and come back first, as Samsung's driver does
// The supplies are the S2DOS05's LDO1, LDO4 and BUCK1 (EN, register 3, bits 0, 3 and 4; bits 1 and 2 are the touchscreen's and stay as they are).
// It sits at 0x60 on TLMM 127 (SDA) and 128 (SCL), bit-banged. This is its own small copy: Sdm845TouchProbe.cpp's bus code keeps its pins in
// globals and polls the touchscreen with them all the time.
struct PmicBus {
    Window pins;
    volatile uint32_t &reg(unsigned pin, unsigned off) {return *reinterpret_cast<volatile uint32_t *>(pins.va + pin * 0x1000 + off);}
    void put(unsigned pin, bool high) {     // open drain: the output is 0, its enable is bit 9
        const uint32_t cfg = reg(pin, 0);
        reg(pin, 0) = high ? cfg & ~(1u << 9) : cfg | 1u << 9;
        __asm__ volatile("dsb sy" ::: "memory");
        wait(5);
    }
    static void wait(uint32_t us) {uint64_t end; clock_interval_to_deadline(us, kMicrosecondScale, &end); while (mach_absolute_time() < end) {}}
    bool in(unsigned pin) {return reg(pin, 4) & 1;}
    void clockHigh() {put(1, true); for (int i = 0; i < 1000 && !in(1); ++i) wait(5);}
    void start() {put(0, true); clockHigh(); put(0, false); put(1, false);}
    void stop() {put(0, false); clockHigh(); put(0, true);}
    bool send(uint8_t byte) {
        for (int i = 7; i >= 0; --i) {put(0, byte >> i & 1); clockHigh(); put(1, false);}
        put(0, true); clockHigh();
        const bool ack = !in(0);
        put(1, false);
        return ack;
    }
    int read(uint8_t from) {
        start();
        bool ok = send(0xc0) && send(from);
        start();
        ok = ok && send(0xc1);
        int value = 0;
        put(0, true);
        for (int i = 0; i < 8; ++i) {clockHigh(); value = value << 1 | in(0); put(1, false);}
        put(0, true); clockHigh(); put(1, false);   // no more bytes
        stop();
        return ok ? value : -1;
    }
    bool write(uint8_t to, uint8_t value) {start(); const bool ok = send(0xc0) && send(to) && send(value); stop(); return ok;}
};
// The bus's pins for one exchange with the chip; they go back to what they were. gPmicLock: the sysctl and the work loop both come here.
static IOLock *gPmicLock;
struct PmicSession {
    PmicBus bus;
    uint32_t cfg[2], io[2];
    bool ok;
    PmicSession() {
        IOLockLock(gPmicLock);
        ok = mapWindow(bus.pins, 0x0397f000, 0x2000);
        if (!ok) return;
        for (unsigned pin = 0; pin < 2; ++pin) {
            cfg[pin] = bus.reg(pin, 0); io[pin] = bus.reg(pin, 4);
            bus.reg(pin, 4) = io[pin] & ~2u;
            bus.reg(pin, 0) = (cfg[pin] & ~0x3ffu) | 3u;     // GPIO, input, pull-up, 2 mA
        }
        bus.wait(100);
    }
    ~PmicSession() {
        if (ok) {
            for (unsigned pin = 0; pin < 2; ++pin) {bus.reg(pin, 4) = io[pin] & 2u; bus.reg(pin, 0) = cfg[pin];}
            __asm__ volatile("dsb sy" ::: "memory");
            bus.pins.map->release();
        }
        IOLockUnlock(gPmicLock);
    }
    int steady(uint8_t from) {const int a = bus.read(from), b = bus.read(from); return a == b ? a : -1;}
};
// Register 0x0e holds the level at which the chip takes the panel's light supply for shorted and cuts it. Lineage raises it at each wake (bits 5 and 6
// set, 0x06 -> 0x66, read over I2C on 2026-12-22: `s2dos05-elvss` 8000 against 2000 in low-power mode).
static void shortCutoff() {
    PmicSession pmic;
    if (!pmic.ok) return;
    const int was = pmic.steady(0x0e);
    const bool sane = was >= 0 && (was & 0x9f) == 0x06;
    if (sane && was != 0x66) pmic.bus.write(0x0e, 0x66);
    IOLog("s9backlight: light supply's short cut-off %#x -> %#x\n", was, sane ? pmic.steady(0x0e) : was);
}
// Is the panel really lit? Status register 2 reads 0xff with the light supply up and 0x3f with it down (Lineage, screen on and asleep), whatever the
// panel's own power mode says.
static bool lightUp(const char *after) {
    int status = -1, cause = -1;
    for (unsigned tries = 0; tries < 10; ++tries) {
        {
            PmicSession pmic;
            if (!pmic.ok) return true;
            status = pmic.steady(0x02);
            if (tries == 9) cause = pmic.bus.read(0x11);
        }
        if (status >= 0 && (status & 0xc0) == 0xc0) break;
        IOSleep(30);
    }
    const bool lit = status >= 0 && (status & 0xc0) == 0xc0;
    IOLog("s9backlight: after %s the light supply is %s (S2DOS05 status %#x, interrupts %#x)\n", after, lit ? "up" : "DOWN", status, cause);
    return lit;
}
static bool panelSupplies(bool on) {
    PmicSession pmic;
    if (!pmic.ok) return false;
    PmicBus &bus = pmic.bus;
    const int was = bus.read(3), again = bus.read(3);
    int now = -1;
    // Only from a state that makes sense: a steady answer, with bits 5-7 clear
    if (was >= 0 && was == again && !(was & 0xe0) && bus.write(3, (uint8_t)(on ? was | 0x19 : was & ~0x19))) now = bus.read(3);
    const bool ok = now >= 0 && (now & 0x19) == (on ? 0x19 : 0) && ((now ^ was) & 6) == 0;
    IOLog("s9backlight: panel supplies %s: S2DOS05 EN %#x -> %#x%s\n", on ? "on" : "off", was, now, ok ? "" : " (failed)");
    return ok;
}
static void panelResetPin(bool high) {
    Window pin;
    if (!mapWindow(pin, 0x03906000, 0x1000)) return;
    *reinterpret_cast<volatile uint32_t *>(pin.va + 4) = high ? 2 : 0;
    __asm__ volatile("dsb sy" ::: "memory");
    pin.map->release();
}
static bool gSuppliesOff;
// Sleep, then no frames, reset held low and the supplies off
static bool panelOff() {
    if (!panelSleep(false)) return false;
    if (!(gInitFlags & 8)) return true;
    if (!gStreamOff) stream(false);
    if (!gStreamOff) return true;            // frames still run: leave it powered
    panelResetPin(false);
    IOSleep(5);
    gSuppliesOff = panelSupplies(false);
    if (!gSuppliesOff) {panelSupplies(true); panelResetPin(true);}
    return true;
}
static bool panelStart(uint32_t flags) {
    if (gSuppliesOff) {
        if (!panelSupplies(true) && !panelSupplies(true)) return false;
        gSuppliesOff = false;
        IOSleep(20);
        flags |= 3;                          // a panel that was off needs the reset, and no frames yet
    }
    if ((flags & 2) && !gStreamOff) stream(false);
    if (flags & 1) {
        Window pin;
        if (!mapWindow(pin, 0x03906000, 0x1000)) return false;
        volatile uint32_t *io = reinterpret_cast<volatile uint32_t *>(pin.va + 4);
        const uint32_t cfg = *reinterpret_cast<volatile uint32_t *>(pin.va), was = *io;
        const uint32_t levels[] = {2, 0, 2};
        for (uint32_t level : levels) {*io = level; __asm__ volatile("dsb sy" ::: "memory"); IOSleep(level ? 10 : 5);}
        IOLog("s9backlight: panel reset pulsed: cfg %#x, in/out %#x -> %#x\n", cfg, was, *io);
        pin.map->release();
    }
    shortCutoff();
    const uint32_t dma = rd(0x3c);                  // CMD_DMA_CTRL: bit 26 low power
    if (flags & 4) wr(0x3c, dma | 1u << 26);
    unsigned sent = 0, failed = 0;
    for (unsigned i = 0; i + 1 < sizeof kPanelInit;) {
        const uint8_t type = kPanelInit[i], count = kPanelInit[i + 1], *payload = &kPanelInit[i + 2];
        i += 2u + count;
        if (type == 0xff) IOSleep(payload[0]);
        else if (type == 0xfe) {if (gStreamOff) stream(true);}
        else if (dsiSend(type, payload, count, false)) ++sent;
        else ++failed;
    }
    brightnessControl(); writeLevel(native_backlight_stats[2] > 0 ? (uint32_t)native_backlight_stats[2] : 1);
    if (flags & 4) wr(0x3c, dma);
    if (!failed) {gPanelOff = false; native_backlight_stats[11] = native_backlight_stats[11] + 1;}
    IOLog("s9backlight: panel start-up (flags %u): %u packets sent, %u failed; power mode %#x, ACK_ERR %#x, DMA_CTRL %#x\n", flags, sent, failed,
          (uint32_t)powerMode(), rd(kAckErr), dma);
    return !failed;
}
// The start-up, and once more from no power at all if the light supply stayed down
static bool panelInit(uint32_t flags) {
    bool ok = panelStart(flags);
    if (lightUp("start-up")) return ok;
    const uint32_t kept = gInitFlags;
    gInitFlags |= 8;
    panelOff();
    gInitFlags = kept;
    IOSleep(300);
    ok = panelStart(flags | 3);
    return lightUp("a second start-up") && ok;
}
static bool panelPower(bool on) {
    const uint32_t want = dispMode();
    if (!want || gPanelOff == !on) return true;
    if (want == 5) return on ? panelInit(gInitFlags) : panelOff();
    if (want == 4) return true;
    if (want == 2 || want == 3) return panelSleep(on);
    const uint8_t dcs[] = {(uint8_t)(on ? 0x29 : 0x28)};
    const bool ok = dsiSend(0x05, dcs, 1, false);
    if (ok) {gPanelOff = !on; native_backlight_stats[on ? 11 : 10] = native_backlight_stats[on ? 11 : 10] + 1;}
    IOLog("s9backlight: panel display %s %s (%d offs, %d ons)\n", on ? "on" : "off", ok ? "sent" : "failed", native_backlight_stats[10],
          native_backlight_stats[11]);
    return ok;
}
// debug.s9panel (2026-12-22, root): one panel or display command, for finding the wake sequence while someone looks at the screen.
//   "w TYPE BYTE..."  a DSI packet (hex; at most 12 bytes)      "r REG"  a DCS read
//   "a VALUE"         pingpong 0's AUTOREFRESH_CONFIG (hex)     "z 0|1"  the driver's own sleep (0) or wake (1)
//   "f"               flush CTL 0's layers and start a frame    "s"      start a frame alone
//   "i FLAGS"         the panel's whole start-up (panelInit)     "m MODE FLAGS [LOWEST]"  s9dispoff= from now on, panelInit's flags
//   "o"               panelOff                                   and the lowest level (all hex)
//   "p"               print pingpong 0 and CTL 0                  "d 0|1"  dim with 0x51 (0) or the row time (1)
//   "q [e VALUE]"     print the S2DOS05's registers 0-0x15        "l LEVEL"  the driver's own level (hex)
static Window gCtl;
static int s9panelSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    char line[80] = {};
    if (!req->newptr) return SYSCTL_OUT(req, line, 1);
    if (!gDsi.va || req->newlen >= sizeof line) return EINVAL;
    const int e = SYSCTL_IN(req, line, req->newlen);
    if (e) return e;
    uint32_t v[14] = {};
    unsigned n = 0;
    for (char *at = line + 1; n < 14;) {
        while (*at == ' ') ++at;
        char *end = at;
        v[n] = (uint32_t)strtoul(at, &end, 16);
        if (end == at) break;
        at = end; ++n;
    }
    if ((!gPp.va && !mapWindow(gPp, 0x0ae71000, 0x2000)) || (!gCtl.va && !mapWindow(gCtl, 0x0ae02000, 0x1000))) return ENOMEM;
    volatile uint32_t *ctl = reinterpret_cast<volatile uint32_t *>(gCtl.va);
    bool ok = true;
    switch (line[0]) {
    case 'w': {
        if (n < 2 || n > 13) return EINVAL;
        uint8_t bytes[12];
        for (unsigned i = 1; i < n; ++i) bytes[i - 1] = (uint8_t)v[i];
        ok = dsiSend((uint8_t)v[0], bytes, n - 1, false);
        break;
    }
    case 'r': {
        const uint8_t reg[] = {(uint8_t)v[0], 0};
        ok = n == 1 && dsiSend(0x06, reg, 2, true);
        break;
    }
    case 'a': if (n != 1) return EINVAL; ppReg(0, 0x30) = v[0]; break;
    case 'z': if (n != 1) return EINVAL; ok = panelSleep(v[0] != 0); break;
    case 'i': if (n != 1) return EINVAL; ok = panelInit(v[0]); break;
    case 'm': if (n < 2 || n > 3) return EINVAL; gModeSet = v[0]; gInitFlags = v[1]; if (n == 3) gLowest = v[2]; break;
    case 'o': ok = panelOff(); break;
    case 'd': if (n != 1) return EINVAL; gAid = v[0] != 0; ok = brightnessControl() && writeLevel(native_backlight_stats[2] > 0 ? (uint32_t)native_backlight_stats[2] : kMaxLevel); break;
    case 'l': if (n != 1) return EINVAL; ok = writeLevel(v[0]); break;
    case 'q': {
        int seen[22];
        {
            PmicSession pmic;
            if (!pmic.ok) return ENOMEM;
            if (n == 2) {if (v[0] != 0x0e) return EINVAL; ok = pmic.bus.write(0x0e, (uint8_t)v[1]);}
            for (unsigned i = 0; i < 22; ++i) seen[i] = pmic.bus.read((uint8_t)i);
        }
        IOLog("s9panel: S2DOS05 0: %x %x %x %x %x %x %x %x 8: %x %x %x %x %x %x %x %x 10: %x %x %x %x %x %x\n", seen[0], seen[1], seen[2], seen[3], seen[4],
              seen[5], seen[6], seen[7], seen[8], seen[9], seen[10], seen[11], seen[12], seen[13], seen[14], seen[15], seen[16], seen[17], seen[18],
              seen[19], seen[20], seen[21]);
        break;
    }
    case 'f': ctl[0x18 / 4] = 3; [[fallthrough]];
    case 's': __asm__ volatile("dsb sy" ::: "memory"); ctl[0x1c / 4] = 1; break;
    case 'p': break;
    default: return EINVAL;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    IOLog("s9panel: \"%s\" %s: read %#x, ACK_ERR %#x, STATUS0 %#x; CTL top %#x flush %#x\n", line, ok ? "done" : "failed", rd(kRdbk0),
          rd(kAckErr), rd(kStatus0), ctl[0x14 / 4], ctl[0x18 / 4]);
    if (line[0] == 'p') for (unsigned i = 0; i < 4; ++i)
        IOLog("s9panel: pp0 +%#x: %#x %#x %#x %#x\n", i * 16, ppReg(0, i * 16), ppReg(0, i * 16 + 4), ppReg(0, i * 16 + 8), ppReg(0, i * 16 + 12));
    return ok ? 0 : EIO;
}
// 0x52 as the panel reports it (two bytes, high first), or -1 (and -1 with the stream stopped: the command would wait for a frame)
int32_t readLevel() {
    if (gStreamOff) return -1;
    const uint8_t reg[] = {0x52, 0x00};
    if (!dsiSend(0x06, reg, 2, true)) return -1;
    const uint32_t rdbk = rd(kRdbk0);
    if ((rdbk >> 24) != 0x22) return -(int32_t)(rdbk >> 24) - 2;  // not a 2-byte DCS short read response
    return (int32_t)((rdbk >> 8) & 0xffff);
}
}  // namespace

SYSCTL_DECL(_debug);
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9panel, CTLTYPE_STRING | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9panelSysctl, "A",
                  "panel commands (Sdm845Backlight.cpp)");

class S9Backlight : public IOService {
    OSDeclareDefaultStructors(S9Backlight)
    IOWorkLoop *loop = nullptr;
    IOTimerEventSource *fade = nullptr, *request = nullptr, *watch = nullptr;
    uint32_t watched = 0;
    uint32_t level = 0, from = 0, to = 0;
    uint64_t start = 0, period = 0;
    unsigned logged = 0;

    static uint64_t now() {return mach_absolute_time();}
    static void requestFired(OSObject *owner, IOTimerEventSource *) {
        S9Backlight *self = static_cast<S9Backlight *>(owner);   // see impersonate()
        if (!self) return;
        native_backlight_request[2] = native_backlight_request[2] + 1;
        const uint64_t request = __atomic_exchange_n(&gRequest, 0ull, __ATOMIC_ACQUIRE);
        if (request >> 63) {native_backlight_request[3] = native_backlight_request[3] + 1; self->beginFade((uint32_t)(request >> 16) & 0xffff, (uint32_t)request & 0xffff);}
    }
    static void watchFired(OSObject *owner, IOTimerEventSource *sender) {
        S9Backlight *self = static_cast<S9Backlight *>(owner);   // see impersonate()
        if (!self) return;
        const uint32_t count = vsyncCount();
        IOLog("s9backlight: watch: level %u, %d requests, vsync events %u (+%u)\n", self->level, native_backlight_request[3], count,
              count - self->watched);
        self->watched = count;
        sender->setTimeoutMS(60000);
    }
    static void fadeStep(OSObject *owner, IOTimerEventSource *sender) {
        S9Backlight *self = static_cast<S9Backlight *>(owner);   // see impersonate()
        if (!self) return;
        const uint64_t elapsed = now() - self->start;
        uint32_t next = self->to;
        if (elapsed < self->period)
            next = (uint32_t)((int64_t)self->from + ((int64_t)self->to - (int64_t)self->from) * (int64_t)elapsed / (int64_t)self->period);
        if (next != self->level && writeLevel(next)) self->level = next;
        if (next != self->to) {sender->setTimeoutMS(kStepMs); return;}
        if (self->to == 0 && self->level == 0) panelPower(false);
        // The fade's end: what the panel holds now. Logged for the first few and then every 32nd, so a long session doesn't fill the log.
        native_backlight_stats[4] = readLevel();
        if (self->logged < 8 || (native_backlight_request[3] & 31) == 0) {
            ++self->logged;
            IOLog("s9backlight: request %d: level %u (asked %d, fade %d ms); panel 0x52 reads %d; %d transfers, %d errors; vsync events %u\n",
                  native_backlight_request[3], self->level, native_backlight_request[0], native_backlight_request[1],
                  native_backlight_stats[4], native_backlight_stats[15], native_backlight_stats[5], vsyncCount());
        }
    }
    // On the work loop: a fade from the level now shown to goal.
    void beginFade(uint32_t goal, uint32_t milliseconds) {
        fade->cancelTimeout();
        if (goal > 0) panelPower(true);
        from = level;
        to = goal;
        start = now();
        nanoseconds_to_absolutetime((uint64_t)milliseconds * NSEC_PER_MSEC, &period);
        fadeStep(this, fade);
    }
    void publish(uint32_t value) {
        OSDictionary *brightness = OSDictionary::withCapacity(3), *milliNits = OSDictionary::withCapacity(3), *parameters = OSDictionary::withCapacity(2);
        OSNumber *min = OSNumber::withNumber(0ULL, 32), *max = OSNumber::withNumber(kMaxLevel, 32), *current = OSNumber::withNumber(value, 32);
        OSNumber *minMilli = OSNumber::withNumber(kMinNits * 1000ULL, 32), *maxMilli = OSNumber::withNumber(kMaxNits * 1000ULL, 32);
        OSNumber *currentMilli = OSNumber::withNumber((uint64_t)value * kMaxNits * 1000 / kMaxLevel, 32);
        if (brightness && milliNits && parameters && min && max && current && minMilli && maxMilli && currentMilli) {
            brightness->setObject("min", min); brightness->setObject("max", max); brightness->setObject("value", current);
            milliNits->setObject("min", minMilli); milliNits->setObject("max", maxMilli); milliNits->setObject("value", currentMilli);
            parameters->setObject("brightness", brightness);
            parameters->setObject("BrightnessMilliNits", milliNits);   // iOS 27's BrightnessControl takes the nits range from here
            setProperty("IODisplayParameters", parameters);
        }
        OSSafeReleaseNULL(min); OSSafeReleaseNULL(max); OSSafeReleaseNULL(current); OSSafeReleaseNULL(minMilli); OSSafeReleaseNULL(maxMilli);
        OSSafeReleaseNULL(currentMilli); OSSafeReleaseNULL(brightness); OSSafeReleaseNULL(milliNits); OSSafeReleaseNULL(parameters);
    }
    // CoreBrightness's Display.m fails without a marketing table (equally spaced slider samples, signed 16.16 nits) and calibration
    // parameters describing the same range (sheng's notes).
    void publishCalibration() {
        const int32_t table[] = {(int32_t)(kMinNits << 16), (int32_t)(kMidNits << 16), (int32_t)(kMaxNits << 16)};
        if (OSData *marketing = OSData::withBytes(table, sizeof table)) {setProperty("backlight-marketing-table", marketing); marketing->release();}
        if (OSData *value = OSData::withBytes(&table[2], sizeof table[2])) {setProperty("LmaxProduct", value); value->release();}
        const struct {const char *key; uint32_t nits;} products[] = {{"LminProduct", kMinNits}, {"LmidProduct", kMidNits}};
        for (const auto &product : products)
            if (OSNumber *value = OSNumber::withNumber(product.nits, 32)) {setProperty(product.key, value); value->release();}
        OSDictionary *calibration = OSDictionary::withCapacity(6);
        if (!calibration) return;
        const struct {const char *key; uint32_t nits;} fields[] = {{"lMinProduct", kMinNits}, {"lMidProduct", kMidNits}, {"lMaxProduct", kMaxNits},
                                                                   {"lMinPanel", kMinNits}, {"lMidPanel", kMidNits}, {"lMaxPanel", kMaxNits}};
        for (const auto &field : fields)
            if (OSNumber *number = OSNumber::withNumber((uint64_t)field.nits << 16, 32)) {calibration->setObject(field.key, number); number->release();}
        setProperty("backlight-calibration-parameters", calibration);
        calibration->release();
    }
    // As sheng's: the service answers getMetaClass with AppleARMPlatform's AppleARMBacklight metaclass (a copied vtable with slot 7
    // replaced: this kernel is plain arm64, no pointer authentication), so IOObjectConformsTo and the sandbox's class walk see that
    // class. The service is never freed, and its event source actions cast statically.
    static inline const OSMetaClass *gAppleClass = nullptr;
    static const OSMetaClass *appleMetaClass(const OSMetaClassBase *) {return gAppleClass;}
    bool impersonate() {
        enum {kSlots = 320, kGetMetaClass = 7};
        const OSSymbol *name = OSSymbol::withCString("AppleARMBacklight");
        gAppleClass = name ? OSMetaClass::getMetaClassWithName(name) : nullptr;
        OSSafeReleaseNULL(name);
        if (!gAppleClass) return false;
        uintptr_t *copy = static_cast<uintptr_t *>(IOMalloc(kSlots * sizeof(uintptr_t)));
        if (!copy) return false;
        memcpy(copy, *reinterpret_cast<uintptr_t **>(this), kSlots * sizeof(uintptr_t));
        copy[kGetMetaClass] = reinterpret_cast<uintptr_t>(&appleMetaClass);
        __asm__ volatile("dmb ish" ::: "memory");
        *reinterpret_cast<uintptr_t **>(this) = copy;
        return true;
    }
public:
    bool startBacklight(uint32_t initial) {
        loop = IOWorkLoop::workLoop();
        fade = IOTimerEventSource::timerEventSource(this, &S9Backlight::fadeStep);
        request = IOTimerEventSource::timerEventSource(this, &S9Backlight::requestFired);
        if (!loop || !fade || !request || loop->addEventSource(fade) || loop->addEventSource(request)) return false;
        uint32_t watchOn = 0;
        if (PE_parse_boot_argn("s9backlight", &watchOn, sizeof watchOn) && watchOn == 2 &&
            (watch = IOTimerEventSource::timerEventSource(this, &S9Backlight::watchFired)) && !loop->addEventSource(watch))
            watch->setTimeoutMS(60000);
        level = to = from = initial;
        // CoreBrightness takes the backlight for the built-in display only when it conforms to AppleARMBacklight; without that, the libEDR
        // server never starts and QuartzCore's synchronous send to it stops the screen (sheng int-236). s9backlight-control=0 leaves
        // backlight-control out.
        uint32_t control = 1;
        PE_parse_boot_argn("s9backlight-control", &control, sizeof control);
        if (control == 1 && impersonate()) {setProperty("NativeSandboxGrantProcess", "backboardd"); setProperty("backlight-control", true);}
        const bool impersonated = control == 1 && gAppleClass;
        publishCalibration();
        publish(level);
        registerService();
        native_backlight_stats[0] = impersonated ? 4 : 3;
        IOLog("s9backlight: published at level %u (%s)\n", level, impersonated ? "as AppleARMBacklight, backlight-control" : "without backlight-control");
        return true;
    }
    // Level for signed 16.16 nits, proportional; a lit panel never rounds down to off.
    static uint32_t levelForNits(int32_t fixed) {
        if (fixed <= 0) return 0;
        const uint64_t scale = (uint64_t)kMaxNits << 16;
        const uint64_t scaled = ((uint64_t)fixed * kMaxLevel + scale / 2) / scale;
        return scaled < 1 ? 1 : scaled > kMaxLevel ? kMaxLevel : (uint32_t)scaled;
    }
    IOReturn setProperties(OSObject *properties) override {
        OSDictionary *dictionary = OSDynamicCast(OSDictionary, properties);
        if (!dictionary) return kIOReturnBadArgument;
        uint32_t goal;
        uint64_t milliseconds = 0;
        if (OSNumber *nits = OSDynamicCast(OSNumber, dictionary->getObject("brightness-nits"))) {
            goal = levelForNits((int32_t)nits->unsigned32BitValue());
        } else if (OSNumber *brightness = OSDynamicCast(OSNumber, dictionary->getObject("brightness"))) {
            OSNumber *fadePeriod = OSDynamicCast(OSNumber, dictionary->getObject("FadePeriod"));
            const int32_t requested = (int32_t)brightness->unsigned32BitValue();
            goal = requested < 0 ? 0 : (uint32_t)requested > kMaxLevel ? kMaxLevel : (uint32_t)requested;
            milliseconds = fadePeriod ? ((uint64_t)fadePeriod->unsigned32BitValue() * 1000) >> 16 : 0;
            if (milliseconds > 5000) milliseconds = 5000;
        } else {
            return kIOReturnSuccess;
        }
        screenDark(goal == 0);
        // s9backlight-floor= keeps the panel from going fully dark (zero is the display turning off) while 0x51's effect is unproven.
        uint32_t floor = 0;
        PE_parse_boot_argn("s9backlight-floor", &floor, sizeof floor);
        // s9dispoff=4 (2026-12-22): the user found that the panel stays black after sleep out (it reports itself on), so it never sleeps.
        if (dispMode() == 4 && floor < gLowest) floor = gLowest;
        if (goal < floor) goal = floor > kMaxLevel ? kMaxLevel : floor;
        bump(1);
        native_backlight_request[0] = (int32_t)goal;
        native_backlight_request[1] = (int32_t)milliseconds;
        // Handed to the work loop without waiting for it (sheng int-277: a runAction here blocks backboardd's brightness thread); a newer
        // request replaces one not yet taken.
        __atomic_store_n(&gRequest, 1ull << 63 | (uint64_t)goal << 16 | milliseconds, __ATOMIC_RELEASE);
        request->setTimeoutUS(1);
        publish(goal);
        return kIOReturnSuccess;
    }
};
OSDefineMetaClassAndStructors(S9Backlight, IOService)

// Called by Sdm845BacklightProbe.cpp once this file's classes are registered. Brightness goes to the top before brightness control is
// turned on, so the panel never shows level 0 on the way.
extern "C" void s9_backlight_start(void) {
    if (!mapWindow(gDsi, kDsi0, 0x400) || !mapWindow(gPage, kCmdPage, 0x1000) || !(gDsiLock = IOLockAlloc())) {fail(1, -12); return;}
    native_backlight_stats[0] = 1;
    // Replies of up to 2 bytes (SET_MAXIMUM_RETURN_PACKET_SIZE): 0x52 is two bytes, and light1 got a 1-byte reply without it.
    if (!(gPmicLock = IOLockAlloc())) {fail(1, -12); return;}
    if (!writeLevel(kMaxLevel) || !brightnessControl()) {fail(2, (int)rd(kIntrCtrl)); IOLog("s9backlight: panel setup failed\n"); return;}
    native_backlight_stats[3] = readLevel();
    // s9autorefresh=<n> (2026-12-16): pingpong 0's autorefresh every n TEs instead of the firmware's 2 (0x80000002, sleep11), for
    // the scroll measurement: with 2 the panel takes a frame at most every 33.3 ms. Only an autorefresh that is on is changed.
    uint32_t every = 0;
    if (PE_parse_boot_argn("s9autorefresh", &every, sizeof every) && every && every < 0x10000 && (gPp.va || mapWindow(gPp, 0x0ae71000, 0x2000))) {
        const uint32_t was = ppReg(0, 0x30);
        if (was & 1u << 31) {ppReg(0, 0x30) = 1u << 31 | every; __asm__ volatile("dsb sy" ::: "memory");}
        IOLog("s9backlight: autorefresh %#x -> %#x\n", was, ppReg(0, 0x30));
    }
    native_backlight_stats[0] = 2;
    IOLog("s9backlight: panel at %u with brightness control on; 0x52 reads %d (ACK_ERR %#x, STATUS0 %#x)\n", kMaxLevel,
          native_backlight_stats[3], rd(kAckErr), rd(kStatus0));
    S9Backlight *backlight = OSTypeAlloc(S9Backlight);
    if (!backlight || !backlight->init() || !backlight->attach(IOService::getPlatform()) || !backlight->startBacklight(kMaxLevel)) {
        if (backlight) backlight->release();
        fail(3, -19); return;
    }
    backlight->release();
    sysctl_register_oid(&sysctl__debug_s9panel);
    PE_parse_boot_argn("s9dark", &gDarkAllowed, sizeof gDarkAllowed);
    sysctl_register_oid(&sysctl__debug_s9dark);
}
