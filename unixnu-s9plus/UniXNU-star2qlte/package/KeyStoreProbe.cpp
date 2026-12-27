// SPDX-License-Identifier: BSD-2-Clause-Patent
// The owned AppleKeyStore (UniXNU's AppleKeyStoreState, NativeKeyStoreEvents.cpp), from UniXNU-sheng's KeyStoreProbe.cpp
// trimmed to what this board uses. The S9+ has no SEP and the kernel collection has no AppleSEPKeyStore, so no
// AppleKeyStore service exists, and MobileKeyBag's MKBEventsRegister (IOServiceGetMatchingService ("AppleKeyStore"))
// returns NULL. liveactivitiesd force-unwraps that result and traps (m3-long6), chronod waits on it, and SpringBoard waits
// on chronod. With offline-key-events=1 aks=1 this publishes the owned service on IOResources; it answers the state
// queries (aks-sls=<n> sets the lock state, default 0 = unlocked; 3 = MobileKeyBag's "no passcode").
// Called from native_legacy_display_late_probe (LegacyDisplayProbe.cpp). Not hardware data protection.
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSSymbol.h>
#include <pexpert/pexpert.h>
#include <mach/kmod.h>
extern "C" void proc_selfname(char *buf, int size);
extern "C" int proc_selfpid(void);
extern kmod_info_t g_kernel_kmod_info;
extern "C" void native_keyevents_static_init(void) __asm__("__GLOBAL__sub_I_NativeKeyStoreEvents.cpp");
extern "C" IOService *native_keyevents_allocate(void);
extern "C" {
volatile uint32_t native_keyevents_stage, native_keyevents_refused_opens;
volatile int native_keyevents_status = -1;
volatile uint32_t native_aks_opens, native_aks_calls;
static volatile uint32_t aks_count[192];   // 24B156's identity selectors are 0x76-0x7f
static volatile int32_t aks_rc[192];
void native_keyevents_open_refused(void) {
    native_keyevents_refused_opens = native_keyevents_refused_opens + 1;
}
bool native_aks_state_enabled(void) {
    static int cached = -1;
    if (cached < 0) {
        unsigned value = 0;
        cached = PE_parse_boot_argn("aks", &value, sizeof(value)) && value == 1;
    }
    return cached == 1;
}
uint32_t native_aks_lock_state(void) {
    static int cached = -1;
    if (cached < 0) {
        unsigned value = 0;
        if (!PE_parse_boot_argn("aks-sls", &value, sizeof(value)) || value > 7) value = 0;
        cached = (int)value;
    }
    return (uint32_t)cached;
}
void native_aks_opened(void) {
    native_aks_opens = native_aks_opens + 1;
}
void native_aks_call(uint32_t selector, int32_t result) {
    native_aks_calls = native_aks_calls + 1;
    if (selector < 192) { aks_count[selector] = aks_count[selector] + 1; aks_rc[selector] = result; }
    // m4-gpu124: no persona exists because usermanagerd never writes /var/keybags/persona.kb; the keybag calls this emulation
    // refuses (31 and 57 among them) are the suspects. The first 48 refusals, with the caller.
    static uint32_t refusals;
    if (result != 0 && refusals < 48) {
        refusals++;
        char name[20] = {};
        proc_selfname(name, sizeof(name));
        IOLog("s9aks: %s[%d] selector %u refused %#x\n", name, proc_selfpid(), selector, (unsigned)result);
    }
}
// The identity that keys software wrapping. sheng uses /chosen's unique-chip-id; this board keeps the chip ID out of the
// kernel's reach (it's never printed or stored), and the Data volume lives in RAM, so a fixed board constant does.
size_t native_aks_device_id(uint8_t *out, size_t capacity) {
    static const char id[] = "star2qlte-unixnu";
    if (capacity < sizeof(id) - 1) return 0;
    memcpy(out, id, sizeof(id) - 1);
    return sizeof(id) - 1;
}
// One line for the log: opens, calls, and selector:count tokens ('e' = the last answer was an error).
void native_aks_report(void) {
    char row[160];
    unsigned used = (unsigned)snprintf(row, sizeof row, "s9aks: stage %u status %d opens %u calls %u refused %u:",
                                       native_keyevents_stage, native_keyevents_status, native_aks_opens, native_aks_calls,
                                       native_keyevents_refused_opens);
    for (unsigned sel = 0; sel < 192 && used < sizeof row - 16; ++sel) {
        if (!aks_count[sel]) continue;
        used += (unsigned)snprintf(row + used, sizeof row - used, " %u:%u%s", sel, aks_count[sel], aks_rc[sel] ? "e" : "");
    }
    IOLog("%s\n", row);
}
void native_keystore_probe(void) {
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("offline-key-events", &enabled, sizeof(enabled)) || enabled != 1 || native_keyevents_stage) return;
    native_keyevents_stage = 1;
    native_keyevents_status = kIOReturnNotPermitted;
    if (!native_aks_state_enabled()) return;
    const OSSymbol *name = OSSymbol::withCString("AppleKeyStore");
    bool absent = name && !OSMetaClass::getMetaClassWithName(name);
    OSSafeReleaseNULL(name);
    if (!absent) { native_keyevents_status = kIOReturnExclusiveAccess; return; }
    IOService *provider = IOService::getResourceService();
    if (!provider) return;
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) return;
    native_keyevents_static_init();
    native_keyevents_status = OSMetaClass::postModLoad(handle);
    if (native_keyevents_status) return;
    native_keyevents_stage = 2;
    IOService *service = native_keyevents_allocate();
    bool initialized = service && service->init();
    bool attached = initialized && service->attach(provider);
    bool started = attached && service->start(provider);
    if (!started) {
        if (attached) service->detach(provider);
        OSSafeReleaseNULL(service);
        native_keyevents_status = kIOReturnError;
        return;
    }
    native_keyevents_status = kIOReturnSuccess;
    native_keyevents_stage = 3;
    IOLog("s9aks: AppleKeyStore published (lock state %u)\n", native_aks_lock_state());
}
}
