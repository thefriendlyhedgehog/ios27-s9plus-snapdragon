// SPDX-License-Identifier: BSD-2-Clause-Patent
// What the kernel does less of while the screen is dark (2026-12-23). uw45's night took 300-350 mA with the screen off: ~900 timer interrupts a
// second, nearly all on the big cores, the L3 at 940 MHz, and Wi-Fi awake the whole time. Sdm845Backlight.cpp turns this on and off with the
// screen; a press of a button turns it off at once, for ten seconds, so a wake doesn't start on slow clocks.
// debug.s9dark is the mask of what is allowed (default kDarkAll), for comparing within one boot; "s9dark:" lines give the changes.
#pragma once
#include <stdint.h>
extern "C" {
#include <kern/thread.h>
#include <kern/sched_prim.h>
}
enum : uint32_t {
  kDarkCores = 1,      // threads go to the small cores (s9-dark.patch)
  kDarkClocks = 2,     // the L3 at its lowest step while the small cores are slow, the governors decide less often
  kDarkPolls = 4,      // touch, Bluetooth, Wi-Fi and the battery thread look less often
  kDarkWifi = 8,       // the Wi-Fi chip sleeps between beacons (PM_FAST)
  kDarkWifiMax = 16,   // PM_MAX instead
  kDarkAll = 15,
};
extern "C" {
extern volatile uint32_t native_s9_dark;       // what applies now: 0 while the screen is lit
void native_s9_dark_press(void);               // a button went down
void native_s9_dark_check(void);               // the ten seconds may be over
}
static inline bool s9Dark(uint32_t what) { return (native_s9_dark & what) != 0; }

// Sleeps litMs, or darkMs while `what` applies; then the screen lighting up ends it
static inline void s9DarkSleep(uint32_t what, uint32_t litMs, uint32_t darkMs)
{
  if (!s9Dark(what)) {
    IOSleep(litMs);
    return;
  }
  assert_wait_timeout((event_t) &native_s9_dark, THREAD_UNINT, darkMs, NSEC_PER_MSEC);
  if (!s9Dark(what)) clear_wait(current_thread(), THREAD_AWAKENED);
  thread_block(THREAD_CONTINUE_NULL);
}
