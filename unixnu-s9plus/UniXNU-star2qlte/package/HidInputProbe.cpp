// SPDX-License-Identifier: BSD-2-Clause-Patent
// The HID input device (UniXNU's ShengHidInput, NativeHidInput.cpp), from UniXNU-sheng's HidInputProbe.cpp trimmed to what this
// board has: the touch-split device is left out (touch goes in the one device, sheng-touch-hid=1). With offline-hid-input=1
// offline-hid-home=1 the device is published on IOResources' IOHIDResource; its report 1 is a Menu (Home) press, report 2 the
// Consumer buttons (bit 1 Power, 2 Volume Increment, 3 Volume Decrement) from native_buttons_set_sink's driver.
// m3-aks3/m3-smp2: SpringBoard draws the lock screen and iOS turns its display off seconds later; nothing could wake it.
// offline-hid-auto-home=<s> presses Home that long after the second presented frame, offline-hid-auto-home-count times (at most
// 64), offline-hid-auto-home-interval apart (at least 5 s), so a hands-off run can wake it. m5-pair1: the display slept under the
// Trust alert with no way to wake it, so a pairing run (xnu-usb4) presses all through. offline-hid-done=<s> ends the run
// that long after the last press (Sdm845UfsProbe.cpp's watchdog feeder stops; the watchdog bites within 30 s).
// Called from native_legacy_display_late_probe (LegacyDisplayProbe.cpp).
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/c++/OSKext.h>
#include <pexpert/pexpert.h>
#include <mach/kmod.h>
#include <kern/thread.h>
extern kmod_info_t g_kernel_kmod_info;
extern "C" void native_hid_static_init(void) __asm__("__GLOBAL__sub_I_NativeHidInput.cpp");
extern "C" IOService *native_hid_input_allocate(void);
extern "C" IOService *native_hid_sensor_allocate(unsigned kind);
extern "C" void native_wdog_stop_after(unsigned seconds);   // Sdm845UfsProbe.cpp
extern "C" {
extern kern_return_t OSKextLoadKextWithIdentifier(const char *);
extern volatile uint32_t native_legacy_transfer_calls;
extern volatile uint32_t native_legacy_swap_accepted_count;   // LegacyDisplayProbe.cpp: frames IOMFB took on the Metal path
volatile uint32_t native_hid_stage, native_hid_resource_found, native_hid_class_size;
volatile int native_hid_load_status = -1, native_hid_matching_load_status = -1, native_hid_input_meta_status = -1;
volatile uint32_t native_hid_input_events[8];
volatile int native_hid_input_results[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
volatile uint32_t native_hid_input_command, native_hid_auto_sent;
// NativeHidInput reads these for its digitizer report; Sdm845TouchProbe.cpp (s9touch=4) writes them
volatile uint32_t native_touch_seq, native_touch_count, native_touch_hid_reports;
volatile int native_touch_xs[12], native_touch_ys[12], native_touch_ids[12];
// The touch driver (Sdm845TouchProbe.cpp, s9touch=4) calls this sink after each frame it publishes
void (*volatile native_touch_sink)(void *);
void *volatile native_touch_sink_context;
void native_touch_set_sink(void (*sink)(void *), void *context) {
    native_touch_sink_context = context;
    native_touch_sink = sink;
}
// The board button driver's sink: NativeHidInput registers here, and Sdm845Buttons.cpp (s9buttons=1) calls it with report 2's bits
void (*volatile native_buttons_sink)(void *, uint32_t);
void *volatile native_buttons_sink_context;
void native_buttons_set_sink(void (*sink)(void *, uint32_t), void *context) {
    native_buttons_sink_context = context;
    native_buttons_sink = sink;
}
// The motion sensors (Sdm845Slpi.cpp, s9slpi=4): each its own HID device, published
// with the touch screen, long before the co-processor runs: backboardd looks for them once, when it starts. 0 accelerometer
// (thousandths of a g), 1 gyroscope (degrees per second), 2 compass (microtesla), all in iOS's axes; 3 orientation (a bit per position),
// 4 ambient light (thousandths of a lux), 5 the raise-to-wake detector (a 26-byte message, Sdm845Slpi.cpp wakeGesture).
static void (*volatile sensorSink[6])(void *, const int32_t *);
static void *volatile sensorContext[6];
void native_sensor_set_sink(unsigned kind, void (*sink)(void *, const int32_t *), void *context) {
    if (kind > 5) return;
    sensorContext[kind] = context;
    sensorSink[kind] = sink;
}
void native_sensor_report(unsigned kind, const int32_t *milli) {
    if (kind < 6 && sensorSink[kind]) sensorSink[kind](sensorContext[kind], milli);
}
static void sensorPublish(IOService *resource, unsigned kind) {
    IOService *device = native_hid_sensor_allocate(kind);
    const bool attached = device && device->init() && device->attach(resource);
    const bool started = attached && device->start(resource);
    if (attached && !started) device->detach(resource);
    if (!started) OSSafeReleaseNULL(device);
    IOLog("s9hid: motion sensor %u %s\n", kind, started ? "published" : "failed");
}
static unsigned autoConfigured, autoFirst, autoCount, autoInterval;
static uint64_t autoNext, autoFrequency;
static uint64_t counterNow(void) { uint64_t v; __asm__ volatile("isb\n\tmrs %0, cntpct_el0" : "=r"(v)); return v; }
// Polled by NativeHidInput's timer (once a second): true sends one Home press
bool native_hid_input_requested(void) {
    // A Home press asked for by a key (Sdm845Buttons.cpp: Bixby), whatever the display has done
    if (native_hid_input_command == 1) {
        native_hid_input_command = 0;
        IOLog("s9hid: Home press (key)\n");
        return true;
    }
    // The display is up: two legacy transfers, or on the Metal path (which may make none: use1) two accepted swaps
    if (native_legacy_transfer_calls < 2 && native_legacy_swap_accepted_count < 2) return false;
    if (!autoConfigured) {
        autoConfigured = 1; autoFirst = 0; autoCount = 1; autoInterval = 20;
        PE_parse_boot_argn("offline-hid-auto-home", &autoFirst, sizeof(autoFirst));
        PE_parse_boot_argn("offline-hid-auto-home-count", &autoCount, sizeof(autoCount));
        PE_parse_boot_argn("offline-hid-auto-home-interval", &autoInterval, sizeof(autoInterval));
        if (autoCount > 64) autoCount = 64;
        if (autoInterval < 5) autoInterval = 5;
        __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(autoFrequency));
        if (autoFirst && autoFrequency) autoNext = counterNow() + (uint64_t)autoFirst * autoFrequency;
    }
    if (autoFirst && autoFrequency && native_hid_auto_sent < autoCount && counterNow() >= autoNext) {
        native_hid_auto_sent = native_hid_auto_sent + 1;
        autoNext += (uint64_t)autoInterval * autoFrequency;
        IOLog("s9hid: Home press %u\n", native_hid_auto_sent);
        // offline-hid-done=<s>: the run is over that long after the last press; s9wdog stops feeding then, so the phone resets
        // into Lineage about 30 s later instead of waiting out s9wdog
        unsigned done = 0;
        if (native_hid_auto_sent == autoCount && PE_parse_boot_argn("offline-hid-done", &done, sizeof(done)) && done) {
            IOLog("s9hid: last Home press; the run ends in %u s\n", done);
            native_wdog_stop_after(done);
        }
        return true;
    }
    return false;
}
// NativeHidInput's events: 0 init, 1 attach, 2 started, 3 timer, 4/5 Home up/down reports, 6 touch report, 7 start failed
void native_hid_input_observed(unsigned event, int result) {
    if (event < 8) { native_hid_input_events[event] = native_hid_input_events[event] + 1; native_hid_input_results[event] = result; }
}
// The digitizer usage pair, from sheng's HidInputProbe.cpp. backboardd (BKHIDDirectTouchEventProcessor) drops a digitizer
// event unless the sending service has PrimaryUsagePage 0x0D and PrimaryUsage 1, 4 or 0x20 ("from unsupported service").
// The one device lists its keyboard collection first, so the event service publishes (1,6); this publishes Digitizer/
// Touch Screen, Built-In and DisplayIntegrated on the event service and its provider once it has matched. m4-touch7:
// without it, 188 swipe reports were accepted and the home screen didn't move.
volatile uint32_t native_hid_digitizer_published_ms = 0xffffffff;
static IORegistryEntry *findEventDriver(IORegistryEntry *parent, unsigned depth) {
    if (!depth) return nullptr;
    OSIterator *it = parent->getChildIterator(gIOServicePlane);
    if (!it) return nullptr;
    IORegistryEntry *found = nullptr;
    while (OSObject *child = it->getNextObject()) {
        IORegistryEntry *entry = OSDynamicCast(IORegistryEntry, child);
        if (!entry) continue;
        if (entry->metaCast("IOHIDEventDriver")) { found = entry; break; }
        if ((found = findEventDriver(entry, depth - 1))) break;
    }
    it->release();
    return found;
}
static bool hasDigitizerPair(IORegistryEntry *driver) {
    OSNumber *page = OSDynamicCast(OSNumber, driver->getProperty("PrimaryUsagePage"));
    OSNumber *usage = OSDynamicCast(OSNumber, driver->getProperty("PrimaryUsage"));
    return page && usage && page->unsigned32BitValue() == 0x0d && usage->unsigned32BitValue() == 4;
}
static void publishDigitizer(IORegistryEntry *driver) {
    driver->setProperty("Built-In", kOSBooleanTrue);
    driver->setProperty("DisplayIntegrated", kOSBooleanTrue);
    driver->setProperty("PrimaryUsagePage", (unsigned long long)0x0d, 32);
    driver->setProperty("PrimaryUsage", (unsigned long long)4, 32);
    if (IORegistryEntry *interface = driver->getParentEntry(gIOServicePlane)) {
        interface->setProperty("Built-In", kOSBooleanTrue);
        interface->setProperty("DisplayIntegrated", kOSBooleanTrue);
        interface->setProperty("PrimaryUsagePage", (unsigned long long)0x0d, 32);
        interface->setProperty("PrimaryUsage", (unsigned long long)4, 32);
    }
}
// backboardd caches the pair about 110 ms after the service registers, so this checks every 2 ms until the service has been
// registered for 10 s (at most 180 s)
static void digitizerPairGuard(void *context, wait_result_t) {
    IORegistryEntry *device = static_cast<IORegistryEntry *>(context);
    unsigned stopAt = 180000;
    for (unsigned ms = 0; ms < stopAt; ms += 2) {
        if (IORegistryEntry *driver = findEventDriver(device, 4)) {
            if (device->getProperty("Built-In") && !hasDigitizerPair(driver)) {
                publishDigitizer(driver);
                if (native_hid_digitizer_published_ms == 0xffffffff) native_hid_digitizer_published_ms = ms;
                IOLog("s9hid: digitizer usage pair published at +%u ms\n", ms);
            }
            IOService *service = OSDynamicCast(IOService, driver);
            if (stopAt == 180000 && service && (service->getState() & kIOServiceRegisteredState) && ms + 10000 < stopAt)
                stopAt = ms + 10000;
        }
        IOSleep(2);
    }
}
// NativeHidInput's once-a-second check: the pair again if the event service lost it
__attribute__((noinline)) void native_hid_live_checkpoint(IOService *device) {
    if (!device || !device->getProperty("Built-In")) return;
    if (IORegistryEntry *driver = findEventDriver(device, 4))
        if (!hasDigitizerPair(driver)) publishDigitizer(driver);
    __asm__ volatile("" ::: "memory");
}
void native_hid_report(void) {
    IOLog("s9hid: stage %u load %d/%d resource %u size %u meta %d; events %u %u %u %u %u %u %u %u; results %d %d %d %d %d %d; home %u; digitizer pair %d ms\n",
          native_hid_stage, native_hid_load_status, native_hid_matching_load_status, native_hid_resource_found, native_hid_class_size,
          native_hid_input_meta_status, native_hid_input_events[0], native_hid_input_events[1], native_hid_input_events[2],
          native_hid_input_events[3], native_hid_input_events[4], native_hid_input_events[5], native_hid_input_events[6],
          native_hid_input_events[7], native_hid_input_results[0], native_hid_input_results[1], native_hid_input_results[2],
          native_hid_input_results[4], native_hid_input_results[5], native_hid_input_results[7], native_hid_auto_sent,
          (int)native_hid_digitizer_published_ms);
}
// The device on IOHIDResource: ShengHidInput's class registered, allocated, attached and started, and the digitizer-pair guard
static void native_hid_attach(IOService *resource) {
    native_hid_resource_found = 1;
    unsigned sendHome = 0;
    PE_parse_boot_argn("offline-hid-home", &sendHome, sizeof(sendHome));
    // 208 bytes: the IOHIDDevice NativeHidInput's ABI was qualified against (IOHIDFamily 2031.120.4)
    if (sendHome == 1 && native_hid_class_size == 208) {
        void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
        if (handle) {
            native_hid_static_init();
            native_hid_input_meta_status = OSMetaClass::postModLoad(handle);
            if (!native_hid_input_meta_status) {
                IOService *device = native_hid_input_allocate();
                bool valid = device && device->metaCast("IOHIDDevice") && device->init();
                native_hid_input_observed(0, valid ? 0 : kIOReturnError);
                bool attached = valid && device->attach(resource);
                native_hid_input_observed(1, attached ? 0 : kIOReturnError);
                bool started = attached && device->start(resource);
                thread_t guard = nullptr;
                if (started && kernel_thread_start(digitizerPairGuard, device, &guard) == KERN_SUCCESS) thread_deallocate(guard);
                unsigned slpi = 0;
                if (PE_parse_boot_argn("s9slpi", &slpi, sizeof slpi) && slpi >= 4)
                    for (unsigned kind = 0; kind < 6; kind++) sensorPublish(resource, kind);
                if (!started) {
                    native_hid_input_observed(7, kIOReturnError);
                    if (attached) device->detach(resource);
                    OSSafeReleaseNULL(device);
                }
            }
        }
    }
    OSSafeReleaseNULL(resource);
}
// IOHIDResource late: wait up to 10 minutes more, then attach as above
static void lateResource(void *, wait_result_t) {
    uint64_t start = counterNow(), frequency;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frequency));
    OSDictionary *match = IOService::serviceMatching("IOHIDResource");
    IOService *resource = match ? IOService::waitForMatchingService(match, 600000000000ULL) : nullptr;
    OSSafeReleaseNULL(match);
    IOLog("s9hid: IOHIDResource %s after %llu s more\n", resource ? "found" : "still missing",
          frequency ? (counterNow() - start) / frequency : 0);
    if (resource) native_hid_attach(resource);
    native_hid_report();
    thread_terminate(current_thread());
}
void native_hid_input_probe(void) {
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("offline-hid-input", &enabled, sizeof(enabled)) || enabled != 1 || native_hid_stage) return;
    native_hid_stage = 1;
    native_hid_load_status = OSKextLoadKextWithIdentifier("com.apple.iokit.IOHIDFamily");
    if (!native_hid_load_status)
        native_hid_matching_load_status = OSKext::loadKextWithIdentifier("com.apple.iokit.IOHIDEventDriver", true, false,
                                                                         kOSKextExcludeNone, kOSKextExcludeNone, nullptr);
    native_hid_stage = 2;
    const OSSymbol *name = OSSymbol::withCString("IOHIDDevice");
    const OSMetaClass *meta = name ? OSMetaClass::getMetaClassWithName(name) : nullptr;
    if (meta) native_hid_class_size = meta->getClassSize();
    OSSafeReleaseNULL(name);
    if (native_hid_load_status == 0) {
        OSDictionary *match = IOService::serviceMatching("IOHIDResource");
        IOService *resource = match ? IOService::waitForMatchingService(match, 5000000000ULL) : nullptr;
        OSSafeReleaseNULL(match);
        if (resource) {
            native_hid_attach(resource);
        } else {
            // m5-usb3a..m5-pair2: since the USB stages, IOHIDResource (matched on IOResources once IOBSD is published) isn't
            // there within 5 s, so no Home press and no touch reached iOS. Keep waiting on a thread of its own.
            thread_t waiter = nullptr;
            if (kernel_thread_start(lateResource, nullptr, &waiter) == KERN_SUCCESS) thread_deallocate(waiter);
        }
    }
    native_hid_stage = 3;
    native_hid_report();
}
}
