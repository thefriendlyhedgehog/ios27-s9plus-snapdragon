// SPDX-License-Identifier: BSD-2-Clause-Patent
// The vibration motor of the S9+ (s9adsp=5, unless s9motor=0; s9motor=2 is a dry run that drives nothing).
//
// A linear resonant motor (MD05 + 1040) behind the MAX77705's motor stage. The stage turns the duty cycle of a 23.1 kHz signal into the drive: 50 % is none,
// more is stronger, and its divider of 128 makes the 180 Hz the motor resonates at. The signal is the clock controller's GP1 on TLMM 57; a PM8998 GPIO (18)
// switches the stage's supply. From Samsung's own driver for this phone (drivers/motor/ss_vibrator.c, max77705_haptic.c, tuning/star2qlte_motor_tuning.dtsi)
// as facts, no code; the wiring was read from Lineage's live device tree.
//
// iOS plays haptics as sound on a device called "Actuator" (package/s9audio, S9Audio's method 1). Here each 256 frames (5.3 ms) become one strength.
//
// Limits: at most Samsung's normal strength (62 % of the range, not the 94 % overdrive); a run is cut after 1 s and the motor then rests 0.5 s, whatever iOS
// plays; the supply is off unless it runs. The MAX77705 is also the charger: only MAINCTRL1 bit 7 and MCONFIG bits 7, 6 and 1 are ever changed.
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <pexpert/pexpert.h>
#include <sys/errno.h>
#include <sys/sysctl.h>

extern "C" int s9_max77705_motor(int on);                 // Sdm845Battery.cpp: 0 done
extern "C" int s9_pm8998_gpio18(int on);                  // Sdm845Bluetooth.cpp: 0 done
extern "C" void s9_haptics_publish(void);                 // Sdm845AudioService.cpp

namespace {
constexpr uint32_t kSliceFrames = 256, kSlices = 64, kSliceUs = 5333;
constexpr uint32_t kM = 2, kN = 104, kStrength = 62, kFloor = 35;   // kFloor: the least that is felt, in % of kStrength
constexpr uint32_t kQuietSlices = 12, kMostSlices = 188, kRestMs = 500;   // 64 ms of nothing ends a run; 1 s cuts it

struct Motor {
    IOLock *lock;
    volatile uint32_t *gp1, *pin;
    uint8_t queue[kSlices];              // strengths, 0 to 100
    uint32_t wr, rd, partial, runs, cuts, dropped;
    int peak, mode;                      // mode 1 the motor, 2 dry
} gMotor;

volatile uint32_t *mapAt(uint64_t at, uint32_t size) {
    IODeviceMemory *d = IODeviceMemory::withRange(at, size);
    IOMemoryMap *m = d ? d->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;   // kept for good
    OSSafeReleaseNULL(d);
    return m ? reinterpret_cast<volatile uint32_t *>(m->getVirtualAddress()) : nullptr;
}
void put(volatile uint32_t &r, uint32_t v) {r = v; __asm__ volatile("dsb sy" ::: "memory");}

// GP1: CBCR 0, CMD_RCGR 4, CFG_RCGR 8, M 0xc, N 0x10, D 0x14. 19.2 MHz / 16 x 2 / 104.
void duty(uint32_t strength) {
    volatile uint32_t *g = gMotor.gp1;
    const uint32_t half = kN / 2, away = half * kStrength / 100 * min(strength, 100u) / 100;
    put(g[2], 2u << 12 | 31);
    put(g[3], kM);
    put(g[4], ~(kN - kM) & 0xff);
    put(g[5], ~((half - away) << 1) & 0xff);
    put(g[1], g[1] | 3);   // update, root on
}
int gWhy;   // of the last failure: the chip's answer, or 10 less the supply's
bool power(bool on) {
    if (gMotor.mode != 1) return true;
    if (on) {
        duty(0);
        if ((gWhy = s9_max77705_motor(1))) {s9_max77705_motor(0); return false;}
        put(gMotor.pin[0], (gMotor.pin[0] & ~(0x3ffu)) | 2u << 2);   // gcc_gp1, 2 mA, no pull
        put(gMotor.gp1[0], gMotor.gp1[0] | 1);
        if (const int supply = s9_pm8998_gpio18(1)) {gWhy = supply - 10; power(false); return false;}
        return true;
    }
    duty(0);
    s9_pm8998_gpio18(0);
    put(gMotor.gp1[0], gMotor.gp1[0] & ~1u);
    put(gMotor.gp1[1], gMotor.gp1[1] & ~2u);
    put(gMotor.pin[1], 0);
    put(gMotor.pin[0], (gMotor.pin[0] & ~(0x3ffu)) | 1u << 9);       // a GPIO again, driven low
    s9_max77705_motor(0);
    return true;
}

// The motor's thread: sleeps until a strength that isn't 0 comes, then one slice each 5.3 ms
void motorThread(void *, wait_result_t) {
    if (gMotor.mode == 1) power(false);
    uint32_t failures = 0;
    for (;;) {
        IOLockLock(gMotor.lock);
        while (gMotor.rd == gMotor.wr) IOLockSleep(gMotor.lock, &gMotor, THREAD_UNINT);
        const bool any = gMotor.queue[gMotor.rd % kSlices] != 0;
        if (!any) gMotor.rd++;
        IOLockUnlock(gMotor.lock);
        if (!any) continue;
        if (failures >= 3) {   // the chip or the supply doesn't answer: leave it alone for this run
            IOLockLock(gMotor.lock); gMotor.rd = gMotor.wr; IOLockUnlock(gMotor.lock);
            continue;
        }
        if (!power(true)) {IOLog("s9motor: could not be switched on: %d (%u in a row)\n", gWhy, ++failures); continue;}
        failures = 0;
        uint64_t slice, next = mach_absolute_time();
        nanoseconds_to_absolutetime(kSliceUs * 1000ull, &slice);
        uint32_t quiet = 0, played = 0, most = 0, last = ~0u;
        while (quiet < kQuietSlices && played < kMostSlices) {
            uint32_t s = 0;
            IOLockLock(gMotor.lock);
            if (gMotor.rd != gMotor.wr) s = gMotor.queue[gMotor.rd++ % kSlices];
            IOLockUnlock(gMotor.lock);
            if (s != last && gMotor.mode == 1) duty(s);
            last = s;
            quiet = s ? 0 : quiet + 1;
            most = max(most, s);
            played++;
            next += slice;
            if (assert_wait_deadline((event_t)&gMotor.mode, THREAD_UNINT, next) == THREAD_WAITING) thread_block(THREAD_CONTINUE_NULL);
        }
        power(false);
        const bool cut = played >= kMostSlices;
        if (++gMotor.runs <= 40 || !(gMotor.runs % 50))
            IOLog("s9motor: run %u: %u ms, strongest %u %%%s%s\n", gMotor.runs, (played - quiet) * kSliceUs / 1000, most, cut ? ", cut" : "",
                  gMotor.mode == 2 ? " (dry)" : "");
        if (cut) {
            gMotor.cuts++;
            IOSleep(kRestMs);
            IOLockLock(gMotor.lock); gMotor.rd = gMotor.wr; IOLockUnlock(gMotor.lock);
        }
    }
}
void push(uint8_t strength) {   // with the lock held
    if (gMotor.wr - gMotor.rd >= kSlices) {gMotor.dropped++; return;}
    gMotor.queue[gMotor.wr++ % kSlices] = strength;
}

}  // namespace

SYSCTL_DECL(_debug);
static int buzzSysctl(struct sysctl_oid *oidp, void *, int, struct sysctl_req *req) {   // debug.s9buzz=MS (at most 300), at 60 %: the motor alone, for a feel test
    int ms = 0;
    const int error = sysctl_handle_int(oidp, &ms, 0, req);
    if (error || !req->newptr) return error;
    if (ms < 1 || ms > 300) return EINVAL;
    IOLockLock(gMotor.lock);
    for (int at = 0; at < ms; at += 5) push(60);
    IOLockWakeup(gMotor.lock, &gMotor, true);
    IOLockUnlock(gMotor.lock);
    return 0;
}
// not SYSCTL_PROC: that makes a permanent node, which can only be registered early (hap1's panic)
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9buzz, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, buzzSysctl, "I", "buzz the S9+'s motor for so many ms");

// What iOS plays on the Actuator: 48 kHz, 16-bit, one channel. Never waits.
extern "C" int s9_motor_write(const int16_t *samples, uint32_t frames) {
    if (!gMotor.lock) return ENXIO;
    bool wake = false;
    IOLockLock(gMotor.lock);
    for (uint32_t i = 0; i < frames; i++) {
        const int v = samples[i] < 0 ? -samples[i] : samples[i];
        if (v > gMotor.peak) gMotor.peak = v;
        if (++gMotor.partial < kSliceFrames) continue;
        const int strength = gMotor.peak < 330 ? 0 : min((int)kFloor + gMotor.peak * (100 - (int)kFloor) / 32767, 100);
        if (strength || gMotor.rd != gMotor.wr) {push((uint8_t)strength); wake = true;}   // silence only after something
        gMotor.partial = 0; gMotor.peak = 0;
    }
    if (wake) IOLockWakeup(gMotor.lock, &gMotor, true);
    IOLockUnlock(gMotor.lock);
    return 0;
}

extern "C" void s9_motor_start(void) {
    int mode = 1;
    PE_parse_boot_argn("s9motor", &mode, sizeof mode);
    if ((mode != 1 && mode != 2) || gMotor.lock) return;
    gMotor.mode = mode;
    if (mode == 1 && (!(gMotor.gp1 = mapAt(0x164000, 0x1000)) || !(gMotor.pin = mapAt(0x03900000 + 0x1000 * 57, 0x1000)))) {
        IOLog("s9motor: no mapping\n");
        return;
    }
    if (mode == 1) IOLog("s9motor: found gp1 cbcr %#x cmd %#x cfg %#x, pin 57 %#x\n", gMotor.gp1[0], gMotor.gp1[1], gMotor.gp1[2], gMotor.pin[0]);
    IOLock *lock = IOLockAlloc();
    if (!lock) return;
    gMotor.lock = lock;
    thread_t thread = nullptr;
    if (kernel_thread_start(motorThread, nullptr, &thread) != KERN_SUCCESS) {IOLog("s9motor: no thread\n"); return;}
    thread_deallocate(thread);
    sysctl_register_oid(&sysctl__debug_s9buzz);
    s9_haptics_publish();
    IOLog("s9motor: ready%s\n", mode == 2 ? " (dry)" : "");
}
