// SPDX-License-Identifier: BSD-2-Clause-Patent
// Starts the panel brightness service (Sdm845Backlight.cpp), on by default (s9backlight=0 leaves it off, 2 adds a klog line each
// minute): board.toml's CoreBrightness text fixups make backboardd take a physical backlight, which this service is. Registers that file's classes with the
// kernel's module (its static initializer, which the build takes out of __mod_init_func), then lets it set up the panel and publish.
// As UniXNU-sheng's package/BacklightProbe.cpp. LegacyDisplayProbe.cpp's late probe calls it, after s9DsiProbe.
#include <IOKit/IOService.h>
#include <libkern/OSKextLib.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>

extern kmod_info_t g_kernel_kmod_info;
extern "C" void s9_backlight_static_init(void) __asm__("__GLOBAL__sub_I_Sdm845Backlight.cpp");
extern "C" void s9_backlight_start(void);
// See Sdm845Backlight.cpp for the meaning of each entry.
extern "C" {volatile int32_t native_backlight_stats[16];}

extern "C" void s9_backlight_probe(void) {
    unsigned enabled = 1;
    PE_parse_boot_argn("s9backlight", &enabled, sizeof enabled);
    if ((enabled != 1 && enabled != 2) || native_backlight_stats[0]) return;
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) {native_backlight_stats[9] = -12; native_backlight_stats[0] = -5; return;}
    s9_backlight_static_init();
    const OSReturn status = OSMetaClass::postModLoad(handle);
    if (status) {native_backlight_stats[9] = status; native_backlight_stats[0] = -5; return;}
    s9_backlight_start();
}
