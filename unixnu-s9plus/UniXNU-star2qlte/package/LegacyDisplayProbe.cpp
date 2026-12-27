// SPDX-License-Identifier: BSD-2-Clause-Patent
// Galaxy S9+ (star2qlte): the board side of UniXNU's GopFramebuffer display (NativeLegacyDisplay over the UEFI GOP
// framebuffer), for iPadOS 17.7.11. Taken from UniXNU-sheng's package/LegacyDisplayProbe.cpp (14bf88a), with only the
// display: sheng's late probe also starts its touch, Wi-Fi, audio, battery, GPU and other board drivers, which this board
// doesn't have. m3-sb1: without a display SpringBoard traps "failed to find the main CADisplay".
// Bounded offline original lifecycle instrument; no desktop claim.
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOUserClient.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSSerialize.h>
#include <libkern/c++/OSData.h>
#include <kern/task.h>
#include <kern/thread.h>
#include <sys/proc.h>
#include <pexpert/pexpert.h>
#include <mach/kmod.h>
#include <machine/machine_routines.h>
extern "C" kmod_info_t g_kernel_kmod_info;
extern "C" void native_legacy_display_static_init(void) __asm__("__GLOBAL__sub_I_NativeLegacyDisplay.cpp");
extern "C" IOService *native_legacy_display_allocate(void);
extern "C" void native_gop_presenter_static_init(void) __asm__("__GLOBAL__sub_I_NativeGOPPresenter.cpp");
extern "C" IOService *native_gop_presenter_create(void);
static IOService *pendingLegacyDisplay;
static IOService *activeGOPPresenter,*activeGOPNub;
// GPU hand-off presenter (fb-gpu=1, phase 4): lives beside the display driver, which offers it frames instead of copying them.
static IOService *gpuHandoffPresenter;
extern "C" bool native_gop_gpu_offer(IOService *,void *display,IOMemoryDescriptor *,uint64_t stride,uint32_t width,uint32_t height,uint32_t format);
extern "C" void native_gop_presenter_set_source(IOService *presenter,IOService *nub);
volatile uint32_t native_legacy_gpu_fallbacks,native_legacy_gpu_last_status;
static IOService *activeLegacyDisplay;
// Keep one diagnostic mapping alive until reboot, even after backend stop.
// The pulse is permanently closed before any system-frame copy.
static IOMemoryMap *diagnosticAnchorMapping;
extern "C" int boot_progress_pulse_anchor(uintptr_t,uint64_t,unsigned,unsigned,unsigned) __attribute__((weak_import));
static IORegistryEntry *unitScaleChosen;
static bool unitScaleAdded,unitRotationAdded;
static void finishUnitScalePolicy(bool keep) {
    if(unitScaleChosen && !keep) {
        if(unitScaleAdded)unitScaleChosen->removeProperty("display-scale");
        if(unitRotationAdded)unitScaleChosen->removeProperty("display-rotation");
    }
    OSSafeReleaseNULL(unitScaleChosen);unitScaleAdded=false;unitRotationAdded=false;
}
static bool publishOrMatchWord(IORegistryEntry *entry,const char *key,uint32_t value,bool &added) {
    OSObject *previous=entry->getProperty(key);
    if(previous) {
        OSData *data=OSDynamicCast(OSData,previous);uint32_t word=0;
        if(!data || data->getLength()!=sizeof(word))return false;
        memcpy(&word,data->getBytesNoCopy(),sizeof(word));return word==value;
    }
    OSData *data=OSData::withBytes(&value,sizeof(value));
    bool result=data && entry->setProperty(key,data);OSSafeReleaseNULL(data);added=result;return result;
}
extern "C" {
volatile uint32_t native_legacy_stage;
volatile int native_legacy_meta_status=-1;
volatile uint32_t native_legacy_init_result,native_legacy_start_result,native_legacy_probe_match;
volatile uint32_t native_legacy_parent_match,native_legacy_object_size,native_legacy_released;
volatile uint64_t native_legacy_object,native_legacy_nub,native_legacy_workloop;
volatile uint32_t native_legacy_guard_slot;
volatile uint64_t native_legacy_guard_object,native_legacy_guard_caller;
volatile int native_legacy_surface_status=-1;
volatile uint32_t native_legacy_surface_found;
volatile uint64_t native_legacy_video_base,native_legacy_video_bytes;
volatile uint64_t native_legacy_gop_map,native_legacy_gop_virtual,native_legacy_gop_physical,native_legacy_gop_bytes;
volatile uint32_t native_legacy_gop_width,native_legacy_gop_height;
volatile uint32_t native_legacy_registration_calls,native_legacy_properties_length;
volatile uint32_t native_legacy_dt_attached;
volatile int native_legacy_unit_scale_status=-1;
volatile uint32_t native_legacy_unit_scale_calls,native_legacy_chosen_scale,native_legacy_chosen_rotation;
volatile uint32_t native_legacy_pm_stage,native_legacy_pm_calls,native_legacy_pm_callbacks,native_legacy_pm_ordinal;
volatile int native_legacy_pm_status=-1;
volatile uint32_t native_legacy_swap_validation_calls,native_legacy_swap_validation_result,native_legacy_swap_validation_reason;
volatile uint64_t native_legacy_swap_request,native_legacy_swap_surface;
volatile uint32_t native_legacy_transfer_calls;
volatile int native_legacy_transfer_status=-1;
volatile uint64_t native_legacy_transfer_bytes,native_legacy_transfer_request;
volatile uint32_t native_legacy_retirement_calls,native_legacy_retired_generation,native_legacy_presented_generation,native_legacy_retired_frames;
volatile uint64_t native_legacy_retired_current,native_legacy_retired_pending;
char native_legacy_properties[4096];
volatile uint32_t native_legacy_client_calls,native_legacy_client_type;
volatile int native_legacy_client_pid,native_legacy_client_status=-1;
volatile uint64_t native_legacy_client_task,native_legacy_client_object;
char native_legacy_client_class[64];
extern kern_return_t OSKextLoadKextWithIdentifier(const char *);
extern int boot_progress_prepare_scanout(void) __attribute__((weak_import));
extern "C" volatile uint32_t native_legacy_direct[14] __attribute__((weak_import));
extern "C" volatile uint32_t native_legacy_direct_back[6] __attribute__((weak_import));   // why: blank, half, bypass, no slot, stop, latching
extern "C" uint64_t native_ufs_dpu_translate(uint32_t iova) __attribute__((weak_import));   // Sdm845UfsProbe.cpp
extern "C" uint32_t native_ufs_dpu_intr(void) __attribute__((weak_import));                 // Sdm845UfsProbe.cpp
extern "C" volatile uint32_t native_legacy_letterbox[4] __attribute__((weak_import));       // NativeLegacyDisplay.cpp
extern void boot_progress_cancel_scanout(void) __attribute__((weak_import));
extern void boot_progress_stage(const char *) __attribute__((weak_import));
volatile uint32_t native_legacy_prepare_calls,native_legacy_prepare_reason,native_legacy_prepare_attempts;
volatile uint32_t native_legacy_prepare_failures,native_legacy_prepare_retried,native_legacy_prepare_max_attempts;
volatile uint64_t native_legacy_prepare_wait_us;
static uint64_t probeNowUs(void) {uint64_t ns;absolutetime_to_nanoseconds(mach_absolute_time(),&ns);return ns/1000;}
// NativeLegacyDisplay's directToBoot: the display went back from the compositor's surface to the boot memory. Logged as it happens, with
// the reason, the slot and display address it left, the last setPowerState ordinal (~0: none yet) and the swaps accepted so far.
extern "C" volatile uint32_t native_legacy_swap_accepted_count;
extern "C" void native_legacy_direct_back_observed(unsigned reason,int slot,uint32_t iova,uint32_t power) {
    static const char *const names[6]={"blank swap","half float","GPU bypass","no slot","stop","latching"};
    const uint64_t us=probeNowUs();
    IOLog("s9direct: back at %llu.%03llu s: %s (slot %d iova %#x, power %d, swaps %u)\n",(unsigned long long)(us/1000000),
          (unsigned long long)(us/1000%1000),reason<6?names[reason]:"?",slot,iova,(int)power,native_legacy_swap_accepted_count);
}
bool native_legacy_prepare_scanout(void) {
    native_legacy_prepare_calls=native_legacy_prepare_calls+1;native_legacy_prepare_reason=0;native_legacy_prepare_attempts=0;
    if (!boot_progress_prepare_scanout) return true;
    if (ml_at_interrupt_context()) {native_legacy_prepare_reason=1;return false;}
    if (!ml_get_interrupts_enabled()) {native_legacy_prepare_reason=2;return false;}
    // Yield to any in-flight diagnostic writer; never spin on a preempted
    // holder or claim a frame that the console can still overwrite.
    const uint64_t began=probeNowUs();
    for (unsigned attempt=0;attempt<100;++attempt) {
        native_legacy_prepare_attempts=attempt+1;
        if (boot_progress_prepare_scanout()) {
            if(attempt) {
                native_legacy_prepare_retried=native_legacy_prepare_retried+1;native_legacy_prepare_wait_us=native_legacy_prepare_wait_us+(probeNowUs()-began);
                if(attempt+1>native_legacy_prepare_max_attempts)native_legacy_prepare_max_attempts=attempt+1;
            }
            return true;
        }
        IOSleep(1);
    }
    native_legacy_prepare_failures=native_legacy_prepare_failures+1;native_legacy_prepare_wait_us=native_legacy_prepare_wait_us+(probeNowUs()-began);
    native_legacy_prepare_reason=3;
    if(boot_progress_cancel_scanout)boot_progress_cancel_scanout();
    return false;
}
// Every exit of the display probes passes here. A probe that did not publish the display (stage 10) says where it stopped, once
// per exit: without the display the OS finds no framebuffer, and the stage is otherwise visible only in memory.
__attribute__((noinline)) void native_legacy_display_checkpoint(void) {
    __asm__ volatile("" ::: "memory");
    if(native_legacy_stage==10)return;
    IOLog("NativeLegacyDisplay: not published: stage %u meta %d init %u surface %d/%u probe %u start %u dt %u scale %d\n",
          native_legacy_stage,native_legacy_meta_status,native_legacy_init_result,native_legacy_surface_status,
          native_legacy_surface_found,native_legacy_probe_match,native_legacy_start_result,native_legacy_dt_attached,
          native_legacy_unit_scale_status);
}
__attribute__((noinline)) void native_legacy_gop_mapping_checkpoint(void) {__asm__ volatile("" ::: "memory");}
__attribute__((noinline)) void native_legacy_client_checkpoint(void) {__asm__ volatile("" ::: "memory");}
void native_legacy_pm_observed(unsigned stage,IOReturn status,unsigned long ordinal) {
    native_legacy_pm_stage=stage;native_legacy_pm_status=status;native_legacy_pm_ordinal=(uint32_t)ordinal;
    native_legacy_pm_calls=native_legacy_pm_calls+1;
    if(stage==3)native_legacy_pm_callbacks=native_legacy_pm_callbacks+1;
}
__attribute__((noinline)) void native_legacy_swap_validation_checkpoint(bool,unsigned,const void *,const void *) {__asm__ volatile("" ::: "memory");}
// Last rejected swap request, copied from the original request layout the validator reads (offsets
// qualified in NativeLegacyDisplay::validateSwap). Observation only; nothing here changes the verdict.
volatile uint32_t native_legacy_swap_accepted_count,native_legacy_swap_rejected_count,native_legacy_rej_reason;
volatile uint64_t native_legacy_rej_surfaces[4];
volatile uint32_t native_legacy_rej_state[3],native_legacy_rej_options[3],native_legacy_rej_size[2],native_legacy_rej_rects[2][4];
char native_legacy_rej_class[32];
volatile uint64_t native_legacy_rej_surface[7];   // width, height, format, planes, stride, allocation, descriptor bytes of the last rejected surface
void native_legacy_surface_rejected(uint64_t width,uint64_t height,uint32_t format,uint32_t planes,uint64_t stride,uint64_t allocation,uint64_t bytes) {
    native_legacy_rej_surface[0]=width;native_legacy_rej_surface[1]=height;native_legacy_rej_surface[2]=format;native_legacy_rej_surface[3]=planes;
    native_legacy_rej_surface[4]=stride;native_legacy_rej_surface[5]=allocation;native_legacy_rej_surface[6]=bytes;
}
// The display's request layout (rectangles, masks, options, dimensions, surfaces); the iPadOS 17 one when the display has none.
extern "C" const unsigned native_legacy_request_layout[6] __attribute__((weak_import));
static void recordRejectedSwap(unsigned reason,const void *request,const void *surface) {
    const unsigned char *bytes=reinterpret_cast<const unsigned char *>(request);
    if(!bytes)return;
    static const unsigned ios17[6]={17,81,792,804,816,2624};
    const unsigned *layout=&native_legacy_request_layout?native_legacy_request_layout:ios17;
    native_legacy_rej_reason=reason;
    uint64_t surfaces[4]={};memcpy(surfaces,bytes+layout[5],sizeof(surfaces));
    for(unsigned i=0;i<4;++i)native_legacy_rej_surfaces[i]=surfaces[i];
    for(unsigned i=0;i<3;++i){uint32_t a=0,b=0;memcpy(&a,bytes+layout[2]+4*i,4);memcpy(&b,bytes+layout[3]+4*i,4);
        native_legacy_rej_state[i]=a;native_legacy_rej_options[i]=b;}
    uint32_t w=0,h=0;memcpy(&w,bytes+layout[4],4);memcpy(&h,bytes+layout[4]+4,4);native_legacy_rej_size[0]=w;native_legacy_rej_size[1]=h;
    const unsigned rectOffsets[2]={layout[0],layout[1]};
    for(unsigned r=0;r<2;++r){uint32_t rect[4]={};memcpy(rect,bytes+rectOffsets[r],sizeof(rect));
        for(unsigned i=0;i<4;++i)native_legacy_rej_rects[r][i]=rect[i];}
    char name[32]={};
    if(surface){const OSObject *object=reinterpret_cast<const OSObject *>(surface);
        const OSMetaClass *meta=object->getMetaClass();const char *cls=meta?meta->getClassName():nullptr;
        if(cls)strlcpy(name,cls,sizeof(name));}
    memcpy(native_legacy_rej_class,name,sizeof(name));
}
// Content statistics of presented frames (copy = kind 0, blank fill = kind 1): the first 32 are kept, with the time
// in seconds since the first frame. A per-frame record shows the animation cadence and when the OS blanks the panel.
#define NATIVE_LEGACY_FRAMES 32
volatile uint32_t native_legacy_frame_count;
volatile uint32_t native_legacy_frame_kind[NATIVE_LEGACY_FRAMES];
volatile uint32_t native_legacy_frame_time[NATIVE_LEGACY_FRAMES];
volatile uint64_t native_legacy_frame_stats[NATIVE_LEGACY_FRAMES][5];
static uint64_t frameEpoch;
void native_legacy_frame_observed(unsigned kind,uint64_t count,uint64_t minx,uint64_t miny,uint64_t maxx,uint64_t maxy) {
    uint32_t n=native_legacy_frame_count;
    uint64_t now,frequency;
    __asm__ volatile("isb\n\tmrs %0, cntpct_el0":"=r"(now));__asm__ volatile("mrs %0, cntfrq_el0":"=r"(frequency));
    if(!frameEpoch)frameEpoch=now;
    if(n<NATIVE_LEGACY_FRAMES) {
        native_legacy_frame_kind[n]=kind;
        native_legacy_frame_time[n]=frequency?(uint32_t)((now-frameEpoch)/frequency):0;
        native_legacy_frame_stats[n][0]=count;native_legacy_frame_stats[n][1]=minx;native_legacy_frame_stats[n][2]=miny;
        native_legacy_frame_stats[n][3]=maxx;native_legacy_frame_stats[n][4]=maxy;
    }
    native_legacy_frame_count=n+1;
    if(n<NATIVE_LEGACY_FRAMES)
        printf("sheng-fb: frame %u kind %u: %llu lit pixels in (%llu,%llu)-(%llu,%llu)\n",n,kind,count,minx,miny,maxx,maxy);
}
volatile uint32_t native_legacy_frame_colors[8][4];
volatile uint64_t native_legacy_frame_color_counts[8][4],native_legacy_frame_color_other[8];
// Called right after the matching native_legacy_frame_observed(); fills slot count-1 (or the blank slot).
void native_legacy_frame_colors_observed(const uint32_t *colors,const uint64_t *counts,uint64_t other) {
    uint32_t n=native_legacy_frame_count;
    if(!n || n>8)return;   // dominant colours are kept for the first eight frames only
    n-=1;
    for(unsigned i=0;i<4;++i){native_legacy_frame_colors[n][i]=colors[i];native_legacy_frame_color_counts[n][i]=counts[i];}
    native_legacy_frame_color_other[n]=other;
}
// The life of every accepted swap, from the kernel's side: validated (the client submitted it), offered to the GPU copy (or started on the CPU),
// and retired. Times are microseconds since boot; the last 64 are kept.
struct SwapEvent {uint64_t submitted,offered,done;uint32_t number;};
static SwapEvent swapEvents[64];static uint32_t swapEventCount;
extern "C" void native_legacy_swap_stage(unsigned stage) {
    const uint64_t now=probeNowUs();
    uint32_t total=swapEventCount;
    if(stage==0) {
        SwapEvent &e=swapEvents[total%64];e={now,0,0,total+1};swapEventCount=total+1;return;
    }
    uint32_t first=total>64?total-64:0;
    for(uint32_t i=first;i<total;++i) {
        SwapEvent &e=swapEvents[i%64];
        if(stage==1 && !e.offered && !e.done){e.offered=now;return;}
        if(stage==2 && !e.done){e.done=now;if(!e.offered)e.offered=now;return;}
    }
}
extern "C" unsigned native_legacy_swap_timeline(char *out,unsigned cap) {
    unsigned at=0;out[0]=0;
    uint32_t total=swapEventCount,first=total>40?total-40:0;
    for(uint32_t i=first;i<total && at+90<cap;++i) {
        const SwapEvent &e=swapEvents[i%64];
        uint64_t previous=i>first?swapEvents[(i-1)%64].submitted:e.submitted;
        at+=snprintf(out+at,cap-at,"W%u t=%llu.%03llus +%llums offer=%lldms done=%lldms\n",e.number,(unsigned long long)(e.submitted/1000000),
            (unsigned long long)((e.submitted/1000)%1000),(unsigned long long)((e.submitted-previous)/1000),
            e.offered?(long long)((e.offered-e.submitted)/1000):-1LL,e.done?(long long)((e.done-e.submitted)/1000):-1LL);
    }
    return at;
}
// The display refresh tick (NativeLegacyDisplay, vsync): vsync messages sent, arms, idle stops, late ticks, starts, refresh
// properties reported at that rate, and the rate.
static volatile uint64_t vsyncEvents[6];
static volatile unsigned vsyncHz;
// Each tick event while the diagnostic export holds a ring (BootDiagExport.c kernel.vsync.bin): (mach time << 3) | event, events as above
// (0 armed, 1 sent, 2 idle stop, 3 late, 4 started, 5 refresh reported). native_legacy_vsync_count counts every one.
extern "C" {uint64_t *native_legacy_vsync_ring;volatile uint32_t native_legacy_vsync_count;}
void native_legacy_vsync_observed(unsigned event,unsigned hz) {
    if(event<6)vsyncEvents[event]=vsyncEvents[event]+1;
    vsyncHz=hz;
    // Counted with or without the ring (Sdm845Backlight.cpp's watch line reads the count).
    const uint32_t n=__atomic_fetch_add(&native_legacy_vsync_count,1u,__ATOMIC_RELAXED);
    if(uint64_t *ring=native_legacy_vsync_ring)ring[n&65535]=(mach_absolute_time()<<3)|(event&7);
}
// What the compositor presents and where each frame goes (NativeLegacyDisplay.cpp native_legacy_formats).
extern "C" volatile uint32_t native_legacy_formats[10] __attribute__((weak_import));
// The scanout report: the prepare counters, the refresh tick (sent stays 0 while no client asks for vsync messages: the macOS render server
// paces itself with its own display timer at the published refresh interval), then the formats: swaps accepted as BGRA/compressed BGRA/half
// float, refused for their format with the last such format, and the frames' paths: fetched by the display pipes, copied by the GPU client
// (8-bit/half float), converted by the CPU (8-bit/half float).
extern "C" unsigned native_legacy_prepare_report(char *out,unsigned cap) {
    unsigned at=(unsigned)snprintf(out,cap,"prepare calls=%u failures=%u retried=%u max_attempts=%u waited_ms=%llu vsync hz=%u sent=%llu arms=%llu idle=%llu late=%llu start=%llu refresh=%llu",
        native_legacy_prepare_calls,native_legacy_prepare_failures,native_legacy_prepare_retried,native_legacy_prepare_max_attempts,
        (unsigned long long)(native_legacy_prepare_wait_us/1000),vsyncHz,(unsigned long long)vsyncEvents[1],(unsigned long long)vsyncEvents[0],
        (unsigned long long)vsyncEvents[2],(unsigned long long)vsyncEvents[3],(unsigned long long)vsyncEvents[4],(unsigned long long)vsyncEvents[5]);
    if(&native_legacy_formats && at<cap) {
        const volatile uint32_t *f=native_legacy_formats;
        at+=(unsigned)snprintf(out+at,cap-at," fmt %u/%u/%u no %u:%08x direct %u gpu %u/%u cpu %u/%u",f[0],f[1],f[2],f[3],f[4],f[5],f[6],f[7],f[8],f[9]);
    }
    return at;
}
void native_legacy_swap_validation_observed(bool accepted,unsigned reason,const void *request,const void *surface) {
    if(accepted)native_legacy_swap_stage(0);
    if(accepted)native_legacy_swap_accepted_count=native_legacy_swap_accepted_count+1;
    else {native_legacy_swap_rejected_count=native_legacy_swap_rejected_count+1;recordRejectedSwap(reason,request,surface);}
    native_legacy_swap_validation_calls=native_legacy_swap_validation_calls+1;
    native_legacy_swap_validation_result=accepted;native_legacy_swap_validation_reason=reason;
    native_legacy_swap_request=(uintptr_t)request;native_legacy_swap_surface=(uintptr_t)surface;
    native_legacy_swap_validation_checkpoint(accepted,reason,request,surface);
}
// Time of the pixel copy into the scanout buffer (counter ticks): swaps completed, last/maximum/sum, for the banner.
volatile uint64_t native_legacy_copy_n,native_legacy_copy_last,native_legacy_copy_max,native_legacy_copy_sum,native_legacy_copy_bytes_last,native_legacy_copy_bytes_sum;
void native_legacy_copy_timing_observed(uint64_t ticks,uint64_t bytes) {
    native_legacy_copy_bytes_last=bytes;native_legacy_copy_bytes_sum=native_legacy_copy_bytes_sum+bytes;
    native_legacy_copy_n=native_legacy_copy_n+1;native_legacy_copy_last=ticks;native_legacy_copy_sum=native_legacy_copy_sum+ticks;
    if(ticks>native_legacy_copy_max)native_legacy_copy_max=ticks;
    if(native_legacy_copy_n<=32) {
        uint64_t frequency;__asm__ volatile("mrs %0, cntfrq_el0":"=r"(frequency));
        printf("sheng-fb: copy %u: %llu bytes in %llu us\n",(unsigned)native_legacy_copy_n,bytes,frequency?ticks*1000000/frequency:0);
    }
}
__attribute__((noinline)) void native_legacy_transfer_observed(IOReturn status,const void *request,uint64_t bytes) {
    native_legacy_transfer_calls=native_legacy_transfer_calls+1;
    if(status==kIOReturnSuccess)native_legacy_swap_stage(2);
    native_legacy_transfer_status=status;native_legacy_transfer_request=(uintptr_t)request;native_legacy_transfer_bytes=bytes;
    if(status!=kIOReturnSuccess && boot_progress_stage) {
        char message[120];snprintf(message,sizeof(message),"DISPLAY COPY FAILED status=%08x prepare=%u tries=%u",
          (unsigned)status,native_legacy_prepare_reason,native_legacy_prepare_attempts);
        boot_progress_stage(message);
    }
}
bool native_legacy_gpu_offer(void *display,IOMemoryDescriptor *memory,uint64_t stride,uint32_t width,uint32_t height,uint32_t format) {
    return gpuHandoffPresenter && native_gop_gpu_offer(gpuHandoffPresenter,display,memory,stride,width,height,format);
}
void native_legacy_gpu_fallback_observed(int status) {
    native_legacy_gpu_last_status=(uint32_t)status;native_legacy_gpu_fallbacks=native_legacy_gpu_fallbacks+1;
}
__attribute__((noinline)) void native_legacy_retirement_observed(IOService *display) {
    const unsigned char *bytes=reinterpret_cast<const unsigned char *>(display);
    uint64_t current=0,pending=0;uint32_t completed=0,presented=0,frames=0;
    memcpy(&current,bytes+5472,8);memcpy(&pending,bytes+5480,8);
    memcpy(&completed,bytes+5820,4);memcpy(&presented,bytes+5824,4);memcpy(&frames,bytes+252,4);
    native_legacy_retired_current=current;native_legacy_retired_pending=pending;
    native_legacy_retired_generation=completed;native_legacy_presented_generation=presented;native_legacy_retired_frames=frames;
    native_legacy_retirement_calls=native_legacy_retirement_calls+1;
}
// The display object's properties as they are now (the registration copy above predates setDisplayRefreshProperties and the rest): for the
// UFS log. Returns the bytes written (NUL-terminated).
extern "C" unsigned native_legacy_properties_now(char *out,unsigned cap) {
    if(!out || !cap)return 0;
    out[0]=0;
    IOService *display=reinterpret_cast<IOService *>(native_legacy_object);
    if(!display)return 0;
    OSSerialize *xml=OSSerialize::withCapacity(8192);
    unsigned size=0;
    if(xml && display->serializeProperties(xml)) {
        size=xml->getLength();if(size>=cap)size=cap-1;
        memcpy(out,xml->text(),size);out[size]=0;
    }
    OSSafeReleaseNULL(xml);
    return size;
}
void native_legacy_registration_observed(IOService *display) {
    native_legacy_registration_calls=native_legacy_registration_calls+1;
    OSSerialize *xml=OSSerialize::withCapacity(2048);
    if(xml && display->serializeProperties(xml)) {
        unsigned size=xml->getLength();if(size>=sizeof(native_legacy_properties))size=sizeof(native_legacy_properties)-1;
        memcpy(native_legacy_properties,xml->text(),size);native_legacy_properties[size]=0;native_legacy_properties_length=size;
    }
    OSSafeReleaseNULL(xml);
}
void native_legacy_client_enter(task_t task,uint32_t type) {
    native_legacy_client_calls=native_legacy_client_calls+1;native_legacy_client_task=(uintptr_t)task;
    native_legacy_client_type=type;native_legacy_client_pid=task?proc_pid((proc_t)get_bsdtask_info(task)):0;
}
// Every framebuffer user client seen (object, pid), with what it does: the original client's vtable is copied and two entries (externalMethod, slot 168,
// and registerNotificationPort(port,type,refCon), slot 175) are pointed at wrappers that count and forward to the original function. The original code
// is not touched; only this object's vptr names the copy. XNU's ARM64 vptr points at slot 0 (the original code dispatches with ldr x8,[vptr,#slot*8]).
enum {kSeenClients=8,kSelectors=96,kRegEvents=8,kVtableSlots=256};
struct ClientStat {
    uintptr_t object;int pid;uint32_t calls,fails;uint32_t selector_calls[kSelectors],selector_fails[kSelectors],selector_status[kSelectors];
    unsigned regs;struct {uint32_t type;uint64_t port;uint32_t ref,status;} reg[kRegEvents];
    uint64_t sel6_first[3],sel6_last[3];uint32_t sel6_distinct;uint64_t sel6_seen[8][3];uint32_t sel6_calls[8],sel6_fails[8],sel6_status[8];
    uint32_t seq_count;struct {uint32_t a,b,c,status,done,presented;} seq[24];
    uintptr_t original_external,original_register;
};
static ClientStat seenClients[kSeenClients];static unsigned seenClientCount;
typedef IOReturn (*ExternalFn)(IOUserClient *,uint32_t,IOExternalMethodArguments *,IOExternalMethodDispatch *,OSObject *,void *);
typedef IOReturn (*RegisterFn)(IOUserClient *,mach_port_t,UInt32,UInt32);
static ClientStat *statFor(IOUserClient *client) {
    for(unsigned i=0;i<seenClientCount;++i)if(seenClients[i].object==(uintptr_t)client)return &seenClients[i];
    return nullptr;
}
static IOReturn wrappedExternal(IOUserClient *client,uint32_t selector,IOExternalMethodArguments *args,IOExternalMethodDispatch *dispatch,OSObject *target,void *ref) {
    ClientStat *stat=statFor(client);
    IOReturn status=stat?reinterpret_cast<ExternalFn>(stat->original_external)(client,selector,args,dispatch,target,ref):kIOReturnNotAttached;
    if(stat) {
        if(selector==6 && args && args->scalarInput && args->scalarInputCount>=3) {
            const uint64_t *in=args->scalarInput;
            if(!stat->sel6_distinct && !stat->sel6_first[0] && !stat->sel6_first[1])memcpy(stat->sel6_first,in,sizeof stat->sel6_first);
            memcpy(stat->sel6_last,in,sizeof stat->sel6_last);
            int at=-1;
            for(unsigned k=0;k<stat->sel6_distinct && k<8;++k)if(!memcmp(stat->sel6_seen[k],in,24))at=(int)k;
            if(at<0 && stat->sel6_distinct<8){at=(int)stat->sel6_distinct++;memcpy(stat->sel6_seen[at],in,24);}
            if(stat->seq_count<24){
                auto &e=stat->seq[stat->seq_count++];e.a=(uint32_t)in[0];e.b=(uint32_t)in[1];e.c=(uint32_t)in[2];e.status=(uint32_t)status;
                const unsigned char *object=reinterpret_cast<const unsigned char *>(native_legacy_object);
                e.done=e.presented=0;if(object){memcpy(&e.done,object+5820,4);memcpy(&e.presented,object+5824,4);}
            }
            if(at>=0){++stat->sel6_calls[at];if(status)++stat->sel6_fails[at];stat->sel6_status[at]=(uint32_t)status;}
        }
        ++stat->calls;if(status)++stat->fails;
        if(selector<kSelectors){++stat->selector_calls[selector];if(status)++stat->selector_fails[selector];stat->selector_status[selector]=(uint32_t)status;}
    }
    return status;
}
static IOReturn wrappedRegister(IOUserClient *client,mach_port_t port,UInt32 type,UInt32 refCon) {
    ClientStat *stat=statFor(client);
    IOReturn status=stat?reinterpret_cast<RegisterFn>(stat->original_register)(client,port,type,refCon):kIOReturnNotAttached;
    if(stat && stat->regs<kRegEvents){auto &e=stat->reg[stat->regs++];e.type=type;e.port=(uint64_t)(uintptr_t)port;e.ref=refCon;e.status=(uint32_t)status;}
    return status;
}
static void interpose(IOUserClient *client,int pid) {
#if __has_feature(ptrauth_calls)
    // The vtable pointer and its entries are signed: a copied vtable would not authenticate. Clients are not interposed.
    (void)client;(void)pid;return;
#endif
    if(seenClientCount>=kSeenClients)return;
    ClientStat &stat=seenClients[seenClientCount];
    memset(&stat,0,sizeof stat);
    uintptr_t *vtable=*reinterpret_cast<uintptr_t **>(client);
    uintptr_t *copy=static_cast<uintptr_t *>(IOMalloc(kVtableSlots*sizeof(uintptr_t)));
    if(!copy)return;
    memcpy(copy,vtable,kVtableSlots*sizeof(uintptr_t));
    stat.object=(uintptr_t)client;stat.pid=pid;stat.original_external=copy[168];stat.original_register=copy[175];
    copy[168]=(uintptr_t)&wrappedExternal;copy[175]=(uintptr_t)&wrappedRegister;
    ++seenClientCount;
    *reinterpret_cast<uintptr_t **>(client)=copy;
}
// The display object's state words the original wait selector tests (offsets 5832..5864, as dwords), for the log.
extern "C" unsigned native_legacy_state_words(char *out,unsigned cap) {
    out[0]=0;
    const unsigned char *object=reinterpret_cast<const unsigned char *>(native_legacy_object);
    if(!object)return 0;
    unsigned at=snprintf(out,cap,"d+5808:");
    for(unsigned o=5808;o<5872 && at+16<cap;o+=4){uint32_t v;memcpy(&v,object+o,4);at+=snprintf(out+at,cap-at," %x",v);}
    return at;
}
extern "C" unsigned native_legacy_clients_dump(char *out,unsigned cap) {
    unsigned at=0;out[0]=0;
    for(unsigned c=0;c<seenClientCount && at+120<cap;++c) {
        const ClientStat &s=seenClients[c];
        at+=snprintf(out+at,cap-at,"C%u pid=%d calls=%u fails=%u regs=%u",c,s.pid,s.calls,s.fails,s.regs);
        for(unsigned r=0;r<s.regs && r<kRegEvents && at+60<cap;++r)
            at+=snprintf(out+at,cap-at," reg(t%u,p%llx,r%x)=%x",s.reg[r].type,(unsigned long long)s.reg[r].port,s.reg[r].ref,s.reg[r].status);
        at+=snprintf(out+at,cap-at,"\n");
        for(unsigned k=0;k<s.sel6_distinct && k<8 && at+100<cap;++k)
            at+=snprintf(out+at,cap-at,"  sel6 args %llx %llx %llx: %u calls %u fails last %x\n",(unsigned long long)s.sel6_seen[k][0],(unsigned long long)s.sel6_seen[k][1],(unsigned long long)s.sel6_seen[k][2],s.sel6_calls[k],s.sel6_fails[k],s.sel6_status[k]);
        for(unsigned k=0;k<s.seq_count && at+90<cap;++k)
            at+=snprintf(out+at,cap-at,"  s6#%u %x %x %x -> %x [5820]=%x [5824]=%x\n",k,s.seq[k].a,s.seq[k].b,s.seq[k].c,s.seq[k].status,s.seq[k].done,s.seq[k].presented);
        unsigned n=0;
        for(unsigned sel=0;sel<kSelectors && at+40<cap;++sel) {
            if(!s.selector_calls[sel])continue;
            if(!n)at+=snprintf(out+at,cap-at,"  sel");
            at+=snprintf(out+at,cap-at," %u:%u/%u/%x",sel,s.selector_calls[sel],s.selector_fails[sel],s.selector_status[sel]);
            if(++n%6==0)at+=snprintf(out+at,cap-at,"\n  sel");
        }
        if(n)at+=snprintf(out+at,cap-at,"\n");
    }
    return at;
}
void native_legacy_client_observed(IOReturn status,IOUserClient *client) {
    if(client && !status)interpose(client,native_legacy_client_pid);
    native_legacy_client_status=status;native_legacy_client_object=(uintptr_t)client;
    if(client)strlcpy(native_legacy_client_class,client->getMetaClass()->getClassName(),sizeof(native_legacy_client_class));
    native_legacy_client_checkpoint();
}
__attribute__((noinline)) bool native_legacy_gop_mapping_observed(IOService *object,IOMemoryMap *mapping,uint32_t width,uint32_t height) {
    if((uintptr_t)object!=native_legacy_object)panic("NativeLegacyDisplay: wrong mapping owner");
    native_legacy_gop_map=(uintptr_t)mapping;native_legacy_gop_virtual=mapping->getVirtualAddress();
    native_legacy_gop_physical=mapping->getPhysicalAddress();native_legacy_gop_bytes=mapping->getLength();
    native_legacy_gop_width=width;native_legacy_gop_height=height;
    if(boot_progress_pulse_anchor && !diagnosticAnchorMapping) {
        PE_Video anchorVideo={};
        if(!PE_current_console(&anchorVideo) && anchorVideo.v_depth==32 &&
           anchorVideo.v_rowBytes<=65536 &&
           anchorVideo.v_width==width && anchorVideo.v_height==height &&
           anchorVideo.v_baseAddr==mapping->getPhysicalAddress() && !anchorVideo.v_rotate) {
            mapping->retain();
            if(boot_progress_pulse_anchor(mapping->getVirtualAddress(),mapping->getLength(),width,height,
                (unsigned)anchorVideo.v_rowBytes))diagnosticAnchorMapping=mapping;
            else mapping->release();
        }
    }
    native_legacy_gop_mapping_checkpoint();
    unsigned enabled=0;PE_parse_boot_argn("offline-legacy-unit-scale",&enabled,sizeof(enabled));
    if(!enabled)return true;
    native_legacy_unit_scale_calls=native_legacy_unit_scale_calls+1;native_legacy_unit_scale_status=1;
    unsigned phase=0;PE_parse_boot_argn("offline-legacy-phase",&phase,sizeof(phase));
    PE_Video video={};
    // The value is the UI scale: logical points = actual scanout pixels / scale (1..3). It changes
    // only the published display-scale; the scanout copy still moves one actual pixel per pixel.
    if(enabled<1 || enabled>3 || phase!=4 || unitScaleChosen || PE_current_console(&video) ||
       video.v_width!=width || video.v_height!=height || video.v_rotate ||
       mapping->getPhysicalAddress()!=video.v_baseAddr)return false;
    // Explicit offline UI policy: `enabled` actual GOP scanout pixels per logical
    // point in each direction (1 = native pixels). This is not physical pixel density,
    // panel timing, an Apple device identity or a synthesized mode list.
    unitScaleChosen=IORegistryEntry::fromPath("/chosen",gIODTPlane);
    if(!unitScaleChosen || !publishOrMatchWord(unitScaleChosen,"display-scale",enabled,unitScaleAdded) ||
       !publishOrMatchWord(unitScaleChosen,"display-rotation",video.v_rotate,unitRotationAdded)) {
        finishUnitScalePolicy(false);return false;
    }
    OSData *scale=OSDynamicCast(OSData,unitScaleChosen->getProperty("display-scale"));
    OSData *rotation=OSDynamicCast(OSData,unitScaleChosen->getProperty("display-rotation"));
    uint32_t actualScale=0,actualRotation=0;
    if(!scale || !rotation || scale->getLength()!=4 || rotation->getLength()!=4) {
        finishUnitScalePolicy(false);return false;
    }
    memcpy(&actualScale,scale->getBytesNoCopy(),4);memcpy(&actualRotation,rotation->getBytesNoCopy(),4);
    native_legacy_chosen_scale=actualScale;native_legacy_chosen_rotation=actualRotation;
    native_legacy_unit_scale_status=actualScale==enabled && actualRotation==video.v_rotate?0:2;
    if(native_legacy_unit_scale_status){finishUnitScalePolicy(false);return false;}
    return true;
}
__attribute__((noreturn,noinline)) void native_legacy_backend_guard(unsigned slot,void *object,void *caller) {
    native_legacy_guard_slot=slot;native_legacy_guard_object=(uintptr_t)object;native_legacy_guard_caller=(uintptr_t)caller;
    panic("NativeLegacyDisplay: leaf=%u caller=%llx stage=%u PM=%u swap=%u/%u copy=%08x bytes=%llu retire=%u handoff=%u/%u",
      slot,(uint64_t)(uintptr_t)caller,native_legacy_stage,native_legacy_pm_stage,
      native_legacy_swap_validation_result,native_legacy_swap_validation_reason,
      (unsigned)native_legacy_transfer_status,native_legacy_transfer_bytes,native_legacy_retirement_calls,
      native_legacy_prepare_reason,native_legacy_prepare_attempts);
}
void native_legacy_display_probe(void);
void native_legacy_display_probe(void) {
    // The registration path and optional original-userclient inspection both
    // reach this boot-thread entry. Run class constructors only once; a second
    // postModLoad would attempt to register the same metaclasses again.
    if(native_legacy_stage)return;
    native_legacy_stage=1;void *handle=OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if(!handle){native_legacy_display_checkpoint();return;}
    native_legacy_display_static_init();native_gop_presenter_static_init();native_legacy_meta_status=OSMetaClass::postModLoad(handle);
    if(native_legacy_meta_status){native_legacy_display_checkpoint();return;}
    PE_Video video={};native_legacy_stage=2;
    if(PE_current_console(&video) || !video.v_baseAddr || !video.v_width || !video.v_height || video.v_depth!=32
        || video.v_rotate || video.v_width>16384 || video.v_height>16384 || video.v_rowBytes<video.v_width*4
        || video.v_rowBytes>UINT64_MAX/video.v_height){native_legacy_display_checkpoint();return;}
    IOService *display=native_legacy_display_allocate();native_legacy_object=(uintptr_t)display;
    if(!display){native_legacy_display_checkpoint();return;}
    native_legacy_object_size=display->getMetaClass()->getClassSize();
    native_legacy_parent_match=(display->metaCast("IOMobileFramebufferLegacy") && display->metaCast("IOMobileFramebuffer") && display->metaCast("IOService"));
    native_legacy_stage=3;native_legacy_init_result=display->init();
    unsigned phase=1;PE_parse_boot_argn("offline-legacy-phase",&phase,sizeof(phase));
    if(native_legacy_init_result && (phase==2 || phase==3 || phase==4)) {
        // IOSurface matches the real IOBSD resource, published by bsd_autoconf.
        // Retain this actual object until that normal lifecycle boundary.
        pendingLegacyDisplay=display;return;
    }
    native_legacy_stage=7;display->release();native_legacy_released=1;native_legacy_stage=8;
    native_legacy_display_checkpoint();
}

// S9+ (m3-disp1): frames are copied into the GOP framebuffer, yet the panel stays black. Two checks, logged to pmsg:
//  - s9fbtest=1: once the display has mapped the framebuffer, paint four bars (red, green, blue, white) over its top
//    eighth and clean them to memory. If they show, the panel still scans the framebuffer after UEFI; they stay until
//    the OS presents its first frame.
//  - with exec-log>=1, every 15 s while s9wdog runs: the swap, copy and client counters, and a 24 x 48 sample of the
//    framebuffer (pixels not black, the first four colours seen, an XOR of the samples), so a black frame tells itself apart
//    from a frame that never arrived.
extern "C" void flush_dcache64(addr64_t addr,unsigned count,int phys);
extern "C" void native_aks_report(void);
extern "C" void native_hid_report(void);
// ArmCpu's bring-up state (smp=1): per core, the step reached (7 running), PSCI CPU_ON's answer, a failure code, and the
// timer interrupts and SGI 0s it has taken
extern "C" {
extern volatile uint32_t armcpu_smp_requested,armcpu_smp_running,armcpu_smp_conduit;
extern volatile uint32_t armcpu_smp_step[8],armcpu_smp_fail[8],armcpu_core_timer[8],armcpu_core_sgi[8];
extern volatile int32_t armcpu_smp_psci_rc[8];
// xnu-12377's s9-sigp-idle-enable.patch: the cores whose SIGPdisabled cpu_idle() had to clear, and how often
extern uint32_t s9_sigp_cleared_mask __attribute__((weak_import));
extern uint32_t s9_sigp_cleared_count __attribute__((weak_import));
extern uint32_t s9_ipi_poll_capped __attribute__((weak_import));
extern uint32_t s9_ipi_poll_handled __attribute__((weak_import));
// s9-idle-wfe.patch and s9-big-cores.patch: how long cross-core signals waited ([0] idle target, [1] busy), in ticks
extern uint64_t s9_sig_wait[2] __attribute__((weak_import)),s9_sig_max[2] __attribute__((weak_import));
extern uint32_t s9_sig_count[2] __attribute__((weak_import));
extern uint32_t s9_idle_wfe_signals __attribute__((weak_import)),s9_big_moves __attribute__((weak_import));
extern uint32_t s9_sync_timeouts __attribute__((weak_import));
extern uint32_t s9_sync_pending_mask __attribute__((weak_import));
extern uint64_t s9_sync_irq_age[8] __attribute__((weak_import));
extern uint64_t s9_sync_tid[8] __attribute__((weak_import));
extern int32_t s9_sync_pid[8] __attribute__((weak_import));
extern uint32_t s9_sync_signal[8] __attribute__((weak_import));
// s9-stackshot-sync-soft.patch: a stackshot abandoned because a core never answered SIGPdebug; which cores, how long
// since each took an IRQ (19.2 ticks per us), and what ran there
static void s9SyncReport(int t) {
    static uint32_t seen=0;
    if(!&s9_sync_timeouts || !&s9_sync_pending_mask || s9_sync_timeouts==seen)return;
    seen=s9_sync_timeouts;
    IOLog("s9sync: %d s: %u stackshot sync timeouts, late cores %#x\n",t,seen,s9_sync_pending_mask);
    for(unsigned c=0;c<8;++c)if(s9_sync_pending_mask&(1u<<c))
        IOLog("s9sync: c%u last IRQ %llu us before, tid %llu pid %d signal %#x\n",c,
              (unsigned long long)(s9_sync_irq_age[c]*10/192),(unsigned long long)s9_sync_tid[c],s9_sync_pid[c],s9_sync_signal[c]);
}
// ArmCpu's GIC diagnostics (drivers/ArmCpu/ArmCpu.cpp), never called until m4-ios27-root55: neither SGI 0 (ICC_SGI1R_EL1, root53)
// nor the software-pended SPIs (armcpu-spi-ipi=1, root54) reached any core, while every core's timer PPI does.
extern volatile uint32_t armcpu_gic_boot[8];
extern volatile uint64_t armcpu_ipi_interrupts;
void armcpu_gic_diag(uint64_t aff,uint32_t *out);
void armcpu_ipi_selftest(uint64_t aff);
}
// Once, from the first s9smp report: the boot core's GIC state, its own SGIs 0-15 (which become pending as Group 1 or 0, and
// what one ICC_SGI1R_EL1 write costs: a write trapped to EL2/EL3 costs far more than the ICC_PMR read beside it), the
// redistributor of cores 0 and 1 (MPIDR 0x000 and 0x100), and whether an SGI 0 sent to core 1 raises the IPI count.
// s9GicReport's results, printed again with every s9smp report: the first one lands in the part of the log the 64 KiB ring
// loses (m4-ios27-root56).
static uint64_t gGicSgi,gGicMpidr,gGicWrite,gGicPmrRead,gGicHppir,gGicIsr,gGicIar,gGicIpiBefore,gGicIpiAfter;
static unsigned gGicPolls;
static uint32_t gGicOwn[8],gGicCore1[8],gGicCore1Pend;
static uint32_t gGicdBefore,gGicdAfter;   // GICD_CTLR before and after setting bit 0 (s9GicReport)
static bool gGicHave=false;
// Core 1's own CPU interface (m4-ios27-root60), read on core 1 by a thread bound there: PMR, IGRPEN1, SRE, CTLR, RPR, DAIF, then
// SGI 0 to itself through ICC_SGI1R_EL1 with IRQs masked and HPPIR1 polled. On its own thread, so a core 1 that never runs it
// can't stop the s9smp reports; the summary shows "c1 none" until it has run.
extern "C" {
void *cpu_to_processor(int cpu);
void *thread_bind(void *processor);
wait_result_t thread_block(thread_continue_t continuation);
int cpu_number(void);
}
static volatile bool gC1Have=false;
static uint64_t gC1[9];
static unsigned gC1Polls;
static void s9Core1Thread(void *,wait_result_t) {
    thread_bind(cpu_to_processor(1));
    thread_block(THREAD_CONTINUE_NULL);
    uint64_t v[9]={},daif,h=1023;
    v[0]=(uint64_t)cpu_number();
    __asm__ volatile("mrs %0, icc_pmr_el1":"=r"(v[1]));
    __asm__ volatile("mrs %0, icc_igrpen1_el1":"=r"(v[2]));
    __asm__ volatile("mrs %0, icc_sre_el1":"=r"(v[3]));
    __asm__ volatile("mrs %0, icc_ctlr_el1":"=r"(v[4]));
    __asm__ volatile("mrs %0, icc_rpr_el1":"=r"(v[5]));
    __asm__ volatile("mrs %0, daif":"=r"(v[6]));
    __asm__ volatile("mrs %0, mpidr_el1":"=r"(v[7]));
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #2\n\tisb":"=r"(daif)::"memory");
    const uint64_t sgi=((v[7]&0xff00000000ULL)<<16)|((v[7]&0xff0000)<<16)|((v[7]&0xff00)<<8)|(1ULL<<(v[7]&0xf));
    __asm__ volatile("dsb ishst\n\tmsr icc_sgi1r_el1, %0\n\tisb"::"r"(sgi):"memory");
    unsigned polls=0;
    for(;polls<20000;polls++){__asm__ volatile("mrs %0, icc_hppir1_el1":"=r"(h));if((h&0xffffff)!=1023)break;__asm__ volatile("isb":::"memory");}
    v[8]=h;
    __asm__ volatile("msr daif, %0\n\tisb"::"r"(daif):"memory");
    for(unsigned i=0;i<9;i++)gC1[i]=v[i];
    gC1Polls=polls;gC1Have=true;
    thread_bind(nullptr);
}
static void s9GicSummary(void) {
    IOLog("s9gic: GICD_CTLR %#x -> %#x\n",gGicdBefore,gGicdAfter);
    if(gC1Have)IOLog("s9gic: c1 cpu %llu pmr %#llx igrpen1 %#llx sre %#llx ctlr %#llx rpr %#llx daif %#llx mpidr %#llx self-SGI hppir1 %#llx after %u polls\n",
                     gC1[0],gC1[1],gC1[2],gC1[3],gC1[4],gC1[5],gC1[6],gC1[7],gC1[8],gC1Polls);
    else IOLog("s9gic: c1 none yet\n");
    if(!gGicHave)return;
    IOLog("s9gic: sum sgi %#llx mpidr %#llx write %llu/%llu hppir1 %#llx polls %u isr %#llx iar %#llx own g %#x en %#x pend %#x waker %#x prio %#x found %u core1 g %#x en %#x pend %#x prio %#x found %u ipi %llu->%llu core1 pend after SGI %#x\n",
          gGicSgi,gGicMpidr,gGicWrite,gGicPmrRead,gGicHppir,gGicPolls,gGicIsr,gGicIar,gGicOwn[0],gGicOwn[1],gGicOwn[2],gGicOwn[4],
          gGicOwn[6],gGicOwn[7],gGicCore1[0],gGicCore1[1],gGicCore1[2],gGicCore1[6],gGicCore1[7],gGicIpiBefore,gGicIpiAfter,gGicCore1Pend);
}
// m4-ios27-root61: Linux sets GICD_CTLR to ARE_NS | EnableGrp1A | EnableGrp1 (0x13); ArmCpu leaves bit 0 clear (0x12). SGIs from
// any core barely pend (root59, root60) while Linux on this phone takes IPIs on all eight cores. Set bit 0 before the self tests.
extern "C" vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
static void s9GicReport(void) {
    if(vm_offset_t gicd=ml_io_map(0x17a00000,0x10000)) {
        volatile uint32_t *ctlr=reinterpret_cast<volatile uint32_t *>(gicd);
        gGicdBefore=*ctlr;
        *ctlr=gGicdBefore|1U;
        __asm__ volatile("dsb sy":::"memory");
        for(unsigned i=0;i<100000 && (*ctlr&0x80000000U);i++){}   // RWP
        gGicdAfter=*ctlr;
    }
    IOLog("s9gic: boot IGROUPR0 %#x ISENABLER0 %#x GICD_CTLR %#x TYPER %#x IGRPMODR0 %#x PMR %#x IGRPEN1 %#x SRE %#x\n",
          armcpu_gic_boot[0],armcpu_gic_boot[1],armcpu_gic_boot[2],armcpu_gic_boot[3],armcpu_gic_boot[4],armcpu_gic_boot[5],
          armcpu_gic_boot[6],armcpu_gic_boot[7]);
    // Not armcpu_sgi_selfprobe: after its Group 1 pass it writes ICC_SGI0R_EL1, and m4-ios27-root55 reset right there. Only Group 1
    // here: SGI 0 to this core itself through ICC_SGI1R_EL1 with IRQs masked, the write's cost against an ICC_PMR read, then whether
    // it shows in ICC_HPPIR1 / ISR_EL1 and in this core's redistributor ISPENDR0 (a pending one is acknowledged and ended here).
    uint64_t mpidr,daif,h=1023,isr=0,iar=1023,ta,tb,tc,td;
    __asm__ volatile("mrs %0, mpidr_el1":"=r"(mpidr));
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #2\n\tisb":"=r"(daif)::"memory");
    const uint64_t sgi=((mpidr&0xff00000000ULL)<<16)|((mpidr&0xff0000)<<16)|((mpidr&0xff00)<<8)|(1ULL<<(mpidr&0xf));
    __asm__ volatile("dsb ishst\n\tisb\n\tmrs %0, cntvct_el0\n\tisb\n\tmsr icc_sgi1r_el1, %2\n\tisb\n\tmrs %1, cntvct_el0"
                     :"=&r"(ta),"=&r"(tb):"r"(sgi):"memory");
    {uint64_t pmr;__asm__ volatile("isb\n\tmrs %0, cntvct_el0\n\tisb\n\tmrs %2, icc_pmr_el1\n\tisb\n\tmrs %1, cntvct_el0"
                     :"=&r"(tc),"=&r"(td),"=&r"(pmr)::"memory");(void)pmr;}
    unsigned polls=0;
    for(;polls<2000;polls++){__asm__ volatile("mrs %0, icc_hppir1_el1":"=r"(h));if((h&0xffffff)!=1023)break;__asm__ volatile("isb":::"memory");}
    __asm__ volatile("mrs %0, isr_el1":"=r"(isr));
    uint32_t own[8];
    armcpu_gic_diag(mpidr&0xff00ffffffULL,own);
    if((h&0xffffff)==0){__asm__ volatile("mrs %0, icc_iar1_el1":"=r"(iar));__asm__ volatile("msr icc_eoir1_el1, %0\n\tisb"::"r"(iar):"memory");}
    __asm__ volatile("msr daif, %0\n\tisb"::"r"(daif):"memory");
    IOLog("s9gic: self SGI1R %#llx from mpidr %#llx: write %llu ticks (pmr read %llu), hppir1 %#llx after %u polls, isr %#llx, iar %#llx\n",
          sgi,mpidr,tb-ta,td-tc,h,polls,isr,iar);
    IOLog("s9gic: own redist IGROUPR0 %#x ISENABLER0 %#x ISPENDR0 %#x IGRPMODR0 %#x WAKER %#x GICD_CTLR %#x IPRIORITYR0 %#x found %u\n",
          own[0],own[1],own[2],own[3],own[4],own[5],own[6],own[7]);
    uint32_t c1[8];
    armcpu_gic_diag(0x100,c1);
    IOLog("s9gic: core 1 redist IGROUPR0 %#x ISENABLER0 %#x ISPENDR0 %#x IGRPMODR0 %#x WAKER %#x IPRIORITYR0 %#x found %u\n",
          c1[0],c1[1],c1[2],c1[3],c1[4],c1[6],c1[7]);
    const uint64_t before=armcpu_ipi_interrupts;
    // With IRQs masked on this core, so nothing here can take it: SGI 0 to core 1, then core 1's ISPENDR0 at once. Pending there
    // but never taken would mean core 1's CPU interface; never pending would mean the send or its routing.
    uint32_t c1after[8];
    {uint64_t d2;__asm__ volatile("mrs %0, daif\n\tmsr daifset, #2\n\tisb":"=r"(d2)::"memory");
     armcpu_ipi_selftest(0x100);
     armcpu_gic_diag(0x100,c1after);
     __asm__ volatile("msr daif, %0\n\tisb"::"r"(d2):"memory");}
    gGicCore1Pend=c1after[2];
    IODelay(20000);
    IOLog("s9gic: SGI 0 to core 1: IPI interrupts %llu -> %llu\n",before,armcpu_ipi_interrupts);
    gGicSgi=sgi;gGicMpidr=mpidr;gGicWrite=tb-ta;gGicPmrRead=td-tc;gGicHppir=h;gGicPolls=polls;gGicIsr=isr;gGicIar=iar;
    for(unsigned i=0;i<8;i++){gGicOwn[i]=own[i];gGicCore1[i]=c1[i];}
    gGicIpiBefore=before;gGicIpiAfter=armcpu_ipi_interrupts;gGicHave=true;
}
// s9gic2 (2026-11-28, A4): what Linux's gic_cpu_config does and ArmCpu's wakeRedistributor doesn't is clear the SGI/PPI active
// bits (GICR_ICACTIVER0). An SGI left active by the firmware can still pend, but is never signalled again until it's deactivated;
// that would fit SGIs that "barely" or never arrive while every timer PPI does. Read only by default: each core's redistributor
// (0x17a60000 + core * 0x20000, MPIDR Aff1 = core) CTLR, WAKER, ISENABLER0, ISPENDR0, ISACTIVER0; this core's ICC_AP1R0_EL1
// (an active priority left set holds the running priority up) and RPR; and the cost of 16 ICC_SGI1R_EL1 writes with an empty
// target list (they raise nothing; a write trapped to EL2 costs far more than the CNTVCT read beside it).
// s9gicfix=1: then also write ICACTIVER0 = 0xff (SGIs 0-7, which nothing here ever legitimately holds active) on every core,
// read ISACTIVER0 back, and send SGI 0 to core 1: the s9smp lines' per-core s counts show whether SGIs flow from then on.
static uint32_t gG2[8][5], gG2After[8];
static uint64_t gG2Ap1r0, gG2Rpr, gG2WriteMin=~0ULL, gG2WriteMax, gG2ReadTicks, gG2IpiBefore, gG2IpiAfter;
static int gG2Fix=-1;
static bool gG2Have=false;
static void s9Gic2Summary(int t) {
    if(!gG2Have)return;
    char row[400]; unsigned used=0;
    for(unsigned c=0;c<8 && used<sizeof(row)-48;c++)
        used+=(unsigned)snprintf(row+used,sizeof(row)-used," c%u ctlr %x waker %x en %x pend %x act %x",c,gG2[c][0],gG2[c][1],
                                 gG2[c][2],gG2[c][3],gG2[c][4]);
    IOLog("s9gic2: %d s:%s\n",t,row);
    used=(unsigned)snprintf(row,sizeof(row),"ap1r0 %#llx rpr %#llx sgi1r write %llu-%llu ticks (cntvct read %llu) fix %d",
                            gG2Ap1r0,gG2Rpr,gG2WriteMin,gG2WriteMax,gG2ReadTicks,gG2Fix);
    if(gG2Fix>0){
        used+=(unsigned)snprintf(row+used,sizeof(row)-used," act after");
        for(unsigned c=0;c<8 && used<sizeof(row)-12;c++)used+=(unsigned)snprintf(row+used,sizeof(row)-used," %x",gG2After[c]);
        if(used<sizeof(row)-48)snprintf(row+used,sizeof(row)-used," sgi0 to core 1: ipi %llu -> %llu",gG2IpiBefore,gG2IpiAfter);
    }
    IOLog("s9gic2: %d s: %s\n",t,row);
}
static void s9Gic2Report(void) {
    int fix=0; PE_parse_boot_argn("s9gicfix",&fix,sizeof fix); gG2Fix=fix;
    vm_offset_t rd=ml_io_map(0x17a60000,8*0x20000);
    if(!rd){IOLog("s9gic2: no redistributor map\n");return;}
    auto r32=[rd](unsigned c,unsigned o){return *reinterpret_cast<volatile uint32_t *>(rd+c*0x20000+o);};
    for(unsigned c=0;c<8;c++){
        gG2[c][0]=r32(c,0x0);gG2[c][1]=r32(c,0x14);
        gG2[c][2]=r32(c,0x10100);gG2[c][3]=r32(c,0x10200);gG2[c][4]=r32(c,0x10300);
    }
    uint64_t daif;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #2\n\tisb":"=r"(daif)::"memory");
    __asm__ volatile("mrs %0, s3_0_c12_c9_0":"=r"(gG2Ap1r0));     // ICC_AP1R0_EL1
    __asm__ volatile("mrs %0, s3_0_c12_c11_3":"=r"(gG2Rpr));      // ICC_RPR_EL1
    for(unsigned i=0;i<16;i++){
        uint64_t a,b;
        // TargetList 0, Aff1 0x7f: no core, so nothing is raised; only the write's own cost is measured
        const uint64_t none=0x7fULL<<16;
        __asm__ volatile("isb\n\tmrs %0, cntvct_el0\n\tmsr s3_0_c12_c11_5, %2\n\tisb\n\tmrs %1, cntvct_el0":"=&r"(a),"=&r"(b):"r"(none):"memory");
        if(b-a<gG2WriteMin)gG2WriteMin=b-a;
        if(b-a>gG2WriteMax)gG2WriteMax=b-a;
    }
    {uint64_t a,b;__asm__ volatile("isb\n\tmrs %0, cntvct_el0\n\tisb\n\tmrs %1, cntvct_el0":"=&r"(a),"=&r"(b)::"memory");gG2ReadTicks=b-a;}
    __asm__ volatile("msr daif, %0\n\tisb"::"r"(daif):"memory");
    if(fix>0){
        for(unsigned c=0;c<8;c++){
            *reinterpret_cast<volatile uint32_t *>(rd+c*0x20000+0x10380)=0xffU;
            __asm__ volatile("dsb sy":::"memory");
        }
        for(unsigned c=0;c<8;c++)gG2After[c]=r32(c,0x10300);
        gG2IpiBefore=armcpu_ipi_interrupts;
        armcpu_ipi_selftest(0x100);
        IODelay(20000);
        gG2IpiAfter=armcpu_ipi_interrupts;
    }
    gG2Have=true;
    s9Gic2Summary(0);
}
// s9gic3 (A4, 2026-11-28): s9gic2 found no SGI left active (ICACTIVER0 0 on every core, AP1R0 0, RPR 0xff). Now the routing:
// SGI 1 broadcast (ICC_SGI1R_EL1 IRM=1: every core but this one, no affinity at all), then SGI 2 to core 1 by affinity (Aff1 1,
// TargetList bit 0, as ArmCpu sends). After each, every core's ISPENDR0 is sampled for 500 us with this core's IRQs masked, and
// the IPI count is read 20 ms later. A broadcast that pends where the targeted one doesn't points at the affinity routing; neither
// pending points before the redistributors. Polled signals (s9ipipoll) handle whatever SGI does arrive, so this is harmless.
static uint32_t gG3Bcast,gG3Tgt;          // cores whose ISPENDR0 showed the SGI's bit within 500 us
static uint64_t gG3IpiB0,gG3IpiB1,gG3IpiT1,gG3Me;
static bool gG3Have=false;
static uint32_t s9Gic3Watch(vm_offset_t rd,unsigned bit){
    uint32_t seen=0;
    uint64_t f,t0,t;
    __asm__ volatile("mrs %0, cntfrq_el0":"=r"(f));
    __asm__ volatile("isb\n\tmrs %0, cntvct_el0":"=r"(t0));
    do {
        for(unsigned c=0;c<8;c++)if(*reinterpret_cast<volatile uint32_t *>(rd+c*0x20000+0x10200)&(1U<<bit))seen|=1U<<c;
        __asm__ volatile("isb\n\tmrs %0, cntvct_el0":"=r"(t));
    } while(t-t0<f/2000);   // 500 us: under the DEVELOPMENT kernel's interrupts-masked limit
    return seen;
}
static void s9Gic3Report(void) {
    vm_offset_t rd=ml_io_map(0x17a60000,8*0x20000);
    if(!rd){IOLog("s9gic3: no redistributor map\n");return;}
    uint64_t daif;
    __asm__ volatile("mrs %0, mpidr_el1":"=r"(gG3Me));
    gG3IpiB0=armcpu_ipi_interrupts;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #2\n\tisb":"=r"(daif)::"memory");
    const uint64_t bcast=(1ULL<<40)|(1ULL<<24);                  // IRM, INTID 1
    __asm__ volatile("dsb ishst\n\tmsr s3_0_c12_c11_5, %0\n\tisb"::"r"(bcast):"memory");
    gG3Bcast=s9Gic3Watch(rd,1);
    __asm__ volatile("msr daif, %0\n\tisb"::"r"(daif):"memory");
    IODelay(20000);
    gG3IpiB1=armcpu_ipi_interrupts;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #2\n\tisb":"=r"(daif)::"memory");
    const uint64_t tgt=(2ULL<<24)|(1ULL<<16)|1ULL;              // INTID 2, Aff1 1, TargetList bit 0: core 1
    __asm__ volatile("dsb ishst\n\tmsr s3_0_c12_c11_5, %0\n\tisb"::"r"(tgt):"memory");
    gG3Tgt=s9Gic3Watch(rd,2);
    __asm__ volatile("msr daif, %0\n\tisb"::"r"(daif):"memory");
    IODelay(20000);
    gG3IpiT1=armcpu_ipi_interrupts;
    gG3Have=true;
}
static void s9Gic3Summary(int t) {
    if(!gG3Have)return;
    IOLog("s9gic3: %d s: from mpidr %#llx: broadcast SGI 1 pended on cores %#x (ipi %llu -> %llu); SGI 2 to core 1 pended on %#x (ipi -> %llu)\n",
          t,gG3Me,gG3Bcast,gG3IpiB0,gG3IpiB1,gG3Tgt,gG3IpiT1);
}
static void s9SmpReport(int t) {
    static bool gicDone=false;
    // The GIC self tests (s9gic, s9gic2, s9gic3) only with s9gictest=1. They were written when no SGI seemed to reach another core; on
    // 2026-12-22 the cause turned out to be ArmCpu.cpp's own send, cut off after "dsb ishst;" (";" starts a comment in Apple's arm64
    // assembler), and so were most of these tests. Since both are fixed the tests' SGIs 1 and 2 do arrive, where ArmCpu panics on
    // them ("unexpected architectural IRQ 1", uw31), so s9gic3 ends the boot.
    static int gicTest=-1;
    if(gicTest<0){gicTest=0;PE_parse_boot_argn("s9gictest",&gicTest,sizeof gicTest);}
    if(gicTest>0) {
    if(gicDone)s9Gic3Summary(t);
    if(!gicDone){gicDone=true;s9Gic2Report();s9Gic3Report();s9Gic3Summary(0);s9GicReport();thread_t th=nullptr;if(kernel_thread_start(&s9Core1Thread,nullptr,&th)==KERN_SUCCESS&&th)thread_deallocate(th);}
    else {s9GicSummary();s9Gic2Summary(t);}
    }
    char row[256];
    unsigned used=(unsigned)snprintf(row,sizeof row,"s9smp: %d s: requested %u running %u conduit %u;",t,armcpu_smp_requested,
                                     armcpu_smp_running,armcpu_smp_conduit);
    for(unsigned c=0;c<8 && used<sizeof row-28;++c)
        used+=(unsigned)snprintf(row+used,sizeof row-used," c%u %u/%d/%u t%u s%u",c,armcpu_smp_step[c],armcpu_smp_psci_rc[c],
                                 armcpu_smp_fail[c],armcpu_core_timer[c],armcpu_core_sgi[c]);
    if(&s9_sigp_cleared_mask && &s9_sigp_cleared_count && used<sizeof row-24)
        used+=(unsigned)snprintf(row+used,sizeof row-used," sigp %#x/%u",s9_sigp_cleared_mask,s9_sigp_cleared_count);
    IOLog("%s\n",row);
    if(&s9_ipi_poll_capped && &s9_ipi_poll_handled)
        IOLog("s9poll: %d s: signals handled by polling %u, idle pops capped %u\n",t,s9_ipi_poll_handled,s9_ipi_poll_capped);
    if(&s9_sig_count && &s9_sig_wait && &s9_sig_max && &s9_idle_wfe_signals && &s9_big_moves) {
        uint64_t us[2],top[2]; uint32_t n[2];
        for(int k=0;k<2;++k) {
            n[k]=__atomic_exchange_n(&s9_sig_count[k],0,__ATOMIC_RELAXED);
            uint64_t sum=__atomic_exchange_n(&s9_sig_wait[k],0,__ATOMIC_RELAXED),most=__atomic_exchange_n(&s9_sig_max[k],0,__ATOMIC_RELAXED);
            absolutetime_to_nanoseconds(n[k]?sum/n[k]:0,&us[k]);absolutetime_to_nanoseconds(most,&top[k]);
            us[k]/=1000;top[k]/=1000;
        }
        IOLog("s9poll: %d s: since the last line, signals to idle cores %u, waited %llu us on average (most %llu); to busy cores %u, %llu us (most %llu); WFE wakes %u, moves to big %u\n",
              t,n[0],us[0],top[0],n[1],us[1],top[1],s9_idle_wfe_signals,s9_big_moves);
    }
}
static void s9DisplayMonitor(void *,wait_result_t) {
    int log=0,wdog=0,test=0;
    PE_parse_boot_argn("exec-log",&log,sizeof log);PE_parse_boot_argn("s9wdog",&wdog,sizeof wdog);
    PE_parse_boot_argn("s9fbtest",&test,sizeof test);
    if(wdog<=0)wdog=60;
    const uint32_t w=native_legacy_gop_width,h=native_legacy_gop_height;
    volatile uint32_t *fb=reinterpret_cast<volatile uint32_t *>(native_legacy_gop_virtual);
    const uint64_t bytes=native_legacy_gop_bytes;
    const uint64_t stride=h?bytes/h/4:0;   // pixels per row
    IOLog("s9fb: display mapped at %#llx (phys %#llx), %u x %u, %llu bytes, %llu pixels per row\n",
          (unsigned long long)native_legacy_gop_virtual,(unsigned long long)native_legacy_gop_physical,w,h,bytes,stride);
    if(test==1 && fb && w && h && stride>=w) {
        static const uint32_t bars[4]={0xffff0000u,0xff00ff00u,0xff0000ffu,0xffffffffu};
        for(uint32_t y=0;y<h/8;++y)for(uint32_t x=0;x<w;++x)fb[y*stride+x]=bars[x*4/w];
        // By virtual address: the framebuffer (0x9d400000) is outside XNU's RAM, and a physical clean panics in phystokv (m3-disp2)
        flush_dcache64((addr64_t)native_legacy_gop_virtual,(unsigned)(stride*4*(h/8)),0);
        IOLog("s9fb: test bars painted over rows 0-%u\n",h/8);
    }
    if(log<1)return;
    uint64_t mapped=0;
    // Every 60 s: at 15 s, m3-lsd1's 1200 s run filled pmsg's 64 KiB and lost the middle of the log
    // Every 5 s a look for a new frame (m3-aks2: SpringBoard drew frames 8-16 within a minute, then the panel went black);
    // the counters every 60 s
    // s9fbscan=1: the per-frame pixel scan and map below. It reads the whole uncached scanout buffer (17 MB) for every new
    // frame and logs 48 lines, which competes with iOS while it animates; without it only the frame count is logged.
    unsigned scan=0;PE_parse_boot_argn("s9fbscan",&scan,sizeof(scan));
    for(int t=0;t<wdog;t+=5) {
        IOSleep(5000);
        if(!scan && native_legacy_copy_n!=mapped) {
            mapped=native_legacy_copy_n;
            IOLog("s9fb: %d s: frame %llu\n",t+5,(unsigned long long)mapped);
        }
        // A new frame since the last look: every pixel counted (thin white text on black slips through the grid) with the
        // box around the lit ones, then a 24 x 48 map of it, '#' lit and '.' black (m3-disp3: mostly black, a little white)
        if(scan && fb && w && h && stride>=w && native_legacy_copy_n!=mapped) {
            mapped=native_legacy_copy_n;
            uint64_t all=0;uint32_t bx0=w,by0=h,bx1=0,by1=0;
            for(uint32_t y=0;y<h;++y)for(uint32_t x=0;x<w;++x)if(fb[y*stride+x]&0xffffffu){
                ++all;if(x<bx0)bx0=x;if(x>bx1)bx1=x;if(y<by0)by0=y;if(y>by1)by1=y;}
            IOLog("s9fb: %d s: frame %llu, %llu pixels lit, box %u,%u-%u,%u\n",t+5,(unsigned long long)mapped,(unsigned long long)all,
                  all?bx0:0,all?by0:0,bx1,by1);
            for(uint32_t gy=0;gy<48;++gy) {
                char row[25];
                for(uint32_t gx=0;gx<24;++gx)row[gx]=(fb[(gy*h/48+h/96)*stride+gx*w/24+w/48]&0xffffffu)?'#':'.';
                row[24]=0;
                IOLog("s9fb: frame %llu row %02u %s\n",(unsigned long long)mapped,gy,row);
            }
        }
        s9SyncReport(t+5);
        if((t+5)%60)continue;
        // The last 40 swaps: when each was submitted, offered to the copy, and done (native_legacy_swap_timeline)
        if(t+5==180 || t+5==240) {
            static char timeline[40*96];
            const unsigned n=native_legacy_swap_timeline(timeline,sizeof(timeline));
            for(char *line=timeline,*end=timeline+n;line<end;) {
                char *next=line;while(next<end && *next!='\n')++next;
                if(next<end)*next=0;
                IOLog("s9swap: %s\n",line);
                line=next+1;
            }
        }
        // Direct scanout (dpu-scanout=2, NativeLegacyDisplay.cpp's counters): flips, surfaces mapped, map failures, latches over 50 ms,
        // longest latch (us), latch total (us), surfaces let go, fell back to the copy, flips back, GPU waits, their total/longest (us)
        if(&native_legacy_direct) {
            const volatile uint32_t *d=native_legacy_direct;
            IOLog("s9direct: %d s: flips %u mapped %u fail %u slow %u longest %u us mean %u us dropped %u copied %u back %u gpu %u/%u/%u\n",
                  t+5,d[0],d[1],d[2],d[3],d[4],d[0]?d[5]/d[0]:0,d[6],d[7],d[8],d[9],d[10],d[11]);
            if(&native_legacy_direct_back) {
                const volatile uint32_t *r=native_legacy_direct_back;
                IOLog("s9direct: %d s: back: blank %u half %u bypass %u noslot %u stop %u latching %u\n",t+5,r[0],r[1],r[2],r[3],r[4],r[5]);
            }
        }
        // The letterbox (NativeLegacyDisplay.cpp, dpu-letterbox-w/-h): its size, frames it let go, geometry changes, and the MDP's
        // interrupt bits since the last line (Sdm845UfsProbe.cpp: INTF underruns 0x55000000, vsyncs 0xaa000000)
        if(&native_legacy_letterbox && native_legacy_letterbox[0]) {
            const volatile uint32_t *l=native_legacy_letterbox;
            IOLog("s9lb: %d s: %u x %u, let go %u, geometry changes %u, mdp intr %#x\n",t+5,l[0],l[1],l[2],l[3],
                  &native_ufs_dpu_intr?native_ufs_dpu_intr():0);
        }
        native_aks_report();   // KeyStoreProbe.cpp: who opens the owned AppleKeyStore, and what they ask
        s9SmpReport(t+5);
        native_hid_report();
        uint32_t lit=0,samples=0,x0r=0,colors[4]={},counts[4]={};
        if(fb && w && h && stride>=w) {
            for(uint32_t gy=0;gy<48;++gy)for(uint32_t gx=0;gx<24;++gx) {
                const uint32_t v=fb[(gy*h/48+h/96)*stride+gx*w/24+w/48]&0xffffffu;
                ++samples;x0r^=v*(samples|1);if(v)++lit;
                for(unsigned i=0;i<4;++i){if(counts[i] && colors[i]==v){++counts[i];break;}if(!counts[i]){colors[i]=v;counts[i]=1;break;}}
            }
        }
        IOLog("s9fb: %d s: stage %u swaps %u/%u (reject %u) copies %llu transfers %u (status %#x) retired %u gen %u/%u clients %u (pid %d %s type %u) pm %u/%d\n",
              t+5,native_legacy_stage,native_legacy_swap_accepted_count,native_legacy_swap_rejected_count,native_legacy_rej_reason,
              (unsigned long long)native_legacy_copy_n,native_legacy_transfer_calls,(unsigned)native_legacy_transfer_status,
              native_legacy_retirement_calls,native_legacy_retired_generation,native_legacy_presented_generation,
              native_legacy_client_calls,native_legacy_client_pid,native_legacy_client_class,native_legacy_client_type,
              native_legacy_pm_stage,native_legacy_pm_status);
        IOLog("s9fb: %d s: sample %u/%u lit, colours %06x x%u %06x x%u %06x x%u %06x x%u, xor %08x\n",t+5,lit,samples,
              colors[0],counts[0],colors[1],counts[1],colors[2],counts[2],colors[3],counts[3],x0r);
        // With direct scanout the panel shows what VIG0 fetches, not the GOP framebuffer above: the same grid through the display's
        // own address and stride (m4-gpu85 read the stale boot buffer as black). The right half is VIG1's, from the same surface.
        if(&native_ufs_dpu_translate && w && h) {
            static IOMemoryMap *vigMap;
            if(!vigMap) {IODeviceMemory *r=IODeviceMemory::withRange(0x0ae05000,0x1000);vigMap=r?r->map(kIOMapInhibitCache):nullptr;if(r)r->release();}
            const volatile uint32_t *vig=vigMap?reinterpret_cast<volatile uint32_t *>(vigMap->getVirtualAddress()):nullptr;
            const uint32_t src=vig?vig[0x14/4]:0,ystride=vig?vig[0x24/4]&0xffff:0;
            uint32_t slit=0,sn=0,sx=0,miss=0,sc[4]={},sk[4]={};
            static char grid[48][25];
            if(src && ystride>=w*4) {
                for(uint32_t gy=0;gy<48;++gy)for(uint32_t gx=0;gx<24;++gx) {
                    const uint64_t pa=native_ufs_dpu_translate(src+(gy*h/48+h/96)*ystride+(gx*w/24+w/48)*4);
                    grid[gy][gx]='?';grid[gy][24]=0;
                    if(!pa){++miss;continue;}
                    const uint32_t v=ml_phys_read_word((vm_offset_t)pa)&0xffffffu;
                    grid[gy][gx]=v?'#':'.';
                    ++sn;sx^=v*(sn|1);if(v)++slit;
                    for(unsigned i=0;i<4;++i){if(sk[i] && sc[i]==v){++sk[i];break;}if(!sk[i]){sc[i]=v;sk[i]=1;break;}}
                }
            }
            IOLog("s9fb: %d s: scanout %#x ystride %#x: sample %u/%u lit (%u unmapped), colours %06x x%u %06x x%u %06x x%u %06x x%u, xor %08x\n",
                  t+5,src,ystride,slit,sn,miss,sc[0],sk[0],sc[1],sk[1],sc[2],sk[2],sc[3],sk[3],sx);
            // The grid itself (as the copy path's "frame N row" lines), when the picture changed since the last one printed
            static uint32_t printedXor;
            if(sn && slit && sx!=printedXor) {
                printedXor=sx;
                for(uint32_t gy=0;gy<48;++gy)IOLog("s9fb: %d s: scanout row %02u %s\n",t+5,gy,grid[gy]);
            }
        }
    }
}
extern "C" void native_keystore_probe(void);
extern "C" void native_hid_input_probe(void);
void native_legacy_display_late_probe(void);
// s9mdss=1: how UEFI left the display engine, for scanning out iOS's surface directly instead of copying it. Reads only.
// SDM845's DPU (mainline dpu_hw_catalog / dpu_hw_sspp.c / dpu_hw_ctl.c): MDP at 0xae01000; source pipes VIG0-3 at +0x4000,
// +0x6000, +0x8000, +0xa000 and DMA0-3 at +0x24000..+0x2a000; CTL0-4 at +0x1000, 0x200 apart. Per pipe: SRC_SIZE 0x00,
// SRC0_ADDR 0x14, SRC_YSTRIDE0 0x24, SRC_FORMAT 0x30, SRC_OP_MODE 0x38; per CTL: LAYER(LM0) 0x00, FLUSH 0x18, START 0x1c.
// The apps SMMU's stream match registers for MDP's streams (0x880-0x887, 0xc80-0xc87) tell whether it reads physical addresses (bypass).
static void s9MdssProbe(void) {
    unsigned enabled=0;
    if(!PE_parse_boot_argn("s9mdss",&enabled,sizeof(enabled)) || !enabled)return;
    IODeviceMemory *range=IODeviceMemory::withRange(0x0ae01000,0x30000);
    IOMemoryMap *map=range?range->map(kIOMapInhibitCache):nullptr;
    if(range)range->release();
    if(!map){IOLog("s9mdss: no mapping\n");return;}
    const uintptr_t mdp=map->getVirtualAddress();
    auto rd=[mdp](unsigned o){return *reinterpret_cast<volatile uint32_t *>(mdp+o);};
    static const struct {const char *name;unsigned at;} pipes[]={{"VIG0",0x4000},{"VIG1",0x6000},{"VIG2",0x8000},{"VIG3",0xa000},
        {"DMA0",0x24000},{"DMA1",0x26000},{"DMA2",0x28000},{"DMA3",0x2a000}};
    PE_Video video={};PE_current_console(&video);
    IOLog("s9mdss: GOP framebuffer %#llx, %lu x %lu, row %lu bytes\n",(unsigned long long)video.v_baseAddr,video.v_width,video.v_height,video.v_rowBytes);
    for(auto &p:pipes) {
        const uint32_t size=rd(p.at),addr=rd(p.at+0x14),stride=rd(p.at+0x24),format=rd(p.at+0x30),op=rd(p.at+0x38);
        IOLog("s9mdss: %s: src %u x %u, addr %#x, ystride %#x, format %#x, op %#x%s\n",p.name,size&0xffff,size>>16,addr,stride,format,op,
              addr && addr==(uint32_t)video.v_baseAddr?" <- the GOP framebuffer":"");
    }
    for(unsigned c=0;c<5;c++) {
        const unsigned at=0x1000+c*0x200;
        IOLog("s9mdss: CTL%u: layer %#x flush %#x start %#x\n",c,rd(at),rd(at+0x18),rd(at+0x1c));
    }
    map->release();
    IODeviceMemory *smmuRange=IODeviceMemory::withRange(0x15000000,0x1000);
    IOMemoryMap *smmuMap=smmuRange?smmuRange->map(kIOMapInhibitCache):nullptr;
    if(smmuRange)smmuRange->release();
    if(smmuMap) {
        const uintptr_t smmu=smmuMap->getVirtualAddress();
        const uint32_t idr0=*reinterpret_cast<volatile uint32_t *>(smmu+0x20);
        const unsigned groups=idr0&0xff;
        for(unsigned i=0;i<groups && i<128;i++) {
            const uint32_t smr=*reinterpret_cast<volatile uint32_t *>(smmu+0x800+4*i);
            if(!(smr&0x80000000u))continue;
            const uint32_t id=smr&0x7fff,mask=(smr>>16)&0x7fff;
            if(((0x880^id)&~mask&0x7fff)!=0 && ((0xc80^id)&~mask&0x7fff)!=0)continue;   // MDP's two stream ranges
            const uint32_t s2cr=*reinterpret_cast<volatile uint32_t *>(smmu+0xc00+4*i);
            IOLog("s9mdss: SMMU group %u: id %#x mask %#x, s2cr %#x (type %u: %s, cb %u)\n",i,id,mask,s2cr,(s2cr>>16)&3,
                  ((s2cr>>16)&3)==1?"bypass":((s2cr>>16)&3)==0?"translate":"fault",s2cr&0xff);
        }
        smmuMap->release();
    }
}
// s9dsi=1: how UEFI left DSI0's command path, before any brightness work sends the panel commands. Reads only.
// Mainline drivers/gpu/drm/msm/registers/display/dsi.xml: DSI0 at 0xae94000 (0x400). SDM845's 6G controller has HW_VERSION at
// 0, which moves every other register 4 bytes up from its XML offset: CTRL 0x04, STATUS0 0x08, CMD_DMA_CTRL 0x3c (bit 28
// FROM_FRAME_BUFFER, 26 LOW_POWER), CMD_CFG0 0x40, CMD_CFG1 0x44, DMA_BASE 0x48, DMA_LEN 0x4c, TRIG_CTRL 0x84 (bits 0-2 DMA
// trigger, 4 = software), TRIG_DMA 0x90, LANE_CTRL 0xac, ERR_INT_MASK0 0x10c, INTR_CTRL 0x110 (bit 0 CMD_DMA_DONE, 1 its mask),
// CLK_CTRL 0x11c. ACK_ERR_STATUS 0x68 latches the panel's last error report.
// s9dsi=2: also read the panel through DSI0's command DMA, as mainline's msm_dsi_host_cmd_rx does, polling instead of an
// interrupt: SET_MAXIMUM_RETURN_PACKET_SIZE 2, then a DCS short read (type 0x06) of 0x0a (power mode: 0x9c is booster on,
// sleep out, normal mode, display on), 0xda-0xdc (the panel's ID bytes), and the standard brightness registers 0x52
// (brightness), 0x54 (control display: bit 5 brightness control on), 0x56 (adaptive brightness), 0x5f (minimum brightness), 0x0c (pixel format). Commands go in the MSM order (header[1],
// header[2], header[0], flags: 0x80 last, 0x40 long, 0x20 read) from a 4 KiB buffer below 4 GiB (the apps SMMU passes MDSS's
// streams through: direct scanout reads physical addresses). BLOCK_DMA_WITHIN_FRAME (TRIG_CTRL bit 12) is set only for the
// transfers, so they wait for MDP's frame. Nothing here changes what the panel shows.
static void s9DsiRead(uintptr_t dsi,unsigned level) {
    auto rd=[dsi](unsigned o){return *reinterpret_cast<volatile uint32_t *>(dsi+o);};
    auto wr=[dsi](unsigned o,uint32_t v){*reinterpret_cast<volatile uint32_t *>(dsi+o)=v;__asm__ volatile("dsb sy":::"memory");};
    // The last page of the splash region (0x9d400000, 36 MiB, no-map in the DT and "Display Reserved" in UEFI's map): outside
    // XNU's RAM and past the 1440 x 2960 frame (0x1042800 bytes), so nothing else uses it. DMA_BASE is 32 bits, and XNU put both an
    // IOBufferMemoryDescriptor "below 4 GiB" (dsi2: 0x10b0fe000) and the kernel image (dsi3: 0x103dd3000) above 4 GiB. With
    // dpu-scanout=2 the display's SMMU bank keeps 0x80000000-0xffffffff identical (Sdm845UfsProbe.cpp), so this address is the
    // IOVA too. Mapped uncached, so the DMA sees the CPU's writes after a dsb.
    const uint64_t pa=0x9f7ff000ull;
    IODeviceMemory *range=IODeviceMemory::withRange(pa,4096);
    IOMemoryMap *pageMap=range?range->map(kIOMapInhibitCache):nullptr;
    if(range)range->release();
    if(!pageMap){IOLog("s9dsi: no command page mapping\n");return;}
    volatile uint8_t *cmd=reinterpret_cast<volatile uint8_t *>(pageMap->getVirtualAddress());
    const uint32_t trig=rd(0x84);
    wr(0x84,trig|1u<<12);
    // One 4-byte short packet at the start of the buffer; returns the polls taken, or 0 if DMA done never came (20 ms)
    auto send=[&](uint8_t h0,uint8_t h1,uint8_t h2,uint8_t flags)->unsigned {
        cmd[0]=h1;cmd[1]=h2;cmd[2]=h0;cmd[3]=flags;
        for(unsigned i=4;i<16;++i)cmd[i]=0xff;
        __asm__ volatile("dsb sy":::"memory");
        wr(0x110,(rd(0x110)&0xaaaaaaaau)|1u);   // keep the mask bits, clear a stale CMD_DMA_DONE
        wr(0x48,(uint32_t)pa);wr(0x4c,4);wr(0x90,1);
        for(unsigned n=1;n<=2000;++n){if(rd(0x110)&1u){wr(0x110,(rd(0x110)&0xaaaaaaaau)|1u);return n;}IODelay(10);}
        return 0;
    };
    // A DCS long write (type 0x39) of up to 8 bytes (command, then parameters), padded with 0xff to 4 bytes
    auto sendLong=[&](const uint8_t *bytes,unsigned count)->unsigned {
        cmd[0]=(uint8_t)count;cmd[1]=0;cmd[2]=0x39;cmd[3]=0xc0;
        for(unsigned i=0;i<12;++i)cmd[4+i]=i<count?bytes[i]:0xff;
        __asm__ volatile("dsb sy":::"memory");
        wr(0x110,(rd(0x110)&0xaaaaaaaau)|1u);
        wr(0x48,(uint32_t)pa);wr(0x4c,4+((count+3)&~3u));wr(0x90,1);
        for(unsigned n=1;n<=2000;++n){if(rd(0x110)&1u){wr(0x110,(rd(0x110)&0xaaaaaaaau)|1u);return n;}IODelay(10);}
        return 0;
    };
    auto readReg=[&](uint8_t r)->unsigned {
        wr(0x1d4,1);wr(0x1d4,0);          // RDBK_DATA_CTRL: clear the readback registers
        const unsigned n=send(0x06,r,0x00,0xa0);
        IOLog("s9dsi: read %#04x: %s after %u polls, RDBK %#010x %#010x %#010x %#010x, ACK_ERR %#x, STATUS0 %#x\n",r,
            n?"done":"NO DMA DONE",n,rd(0x6c),rd(0x70),rd(0x74),rd(0x78),rd(0x68),rd(0x08));
        return n;
    };
    IOLog("s9dsi: command buffer at %#llx\n",(unsigned long long)pa);
    if(!pa||pa>>32){IOLog("s9dsi: buffer not below 4 GiB, not sending\n");}
    else {
        const unsigned m=send(0x37,0x02,0x00,0x80);
        IOLog("s9dsi: max return size 2: %s after %u polls, ACK_ERR %#x\n",m?"done":"NO DMA DONE",m,rd(0x68));
        static const uint8_t regs[]={0x0a,0xda,0xdb,0xdc,0x52,0x54,0x56,0x5f,0x0c};
        bool ok=m!=0;
        for(uint8_t r:regs){if(!ok)break;ok=readReg(r)!=0;}
        // s9dsi=3: does the panel take standard DCS brightness? Brightness control on (0x53 = 0x20, BCTRL) and brightness at
        // its maximum (0x51 = 0x03ff, so nothing can get darker), then read 0x52 and 0x54 back. dsi5 read both as 0.
        if(ok&&level>=3) {
            const unsigned c=send(0x15,0x53,0x20,0x80);
            static const uint8_t bright[]={0x51,0x03,0xff};
            const unsigned b=c?sendLong(bright,3):0;
            IOLog("s9dsi: wrote 0x53=0x20 (%s) and 0x51=0x03ff (%s), ACK_ERR %#x\n",c?"done":"NO DMA DONE",b?"done":"NO DMA DONE",rd(0x68));
            if(b){readReg(0x52);readReg(0x54);readReg(0x0a);}
        }
    }
    wr(0x84,trig);
    IOLog("s9dsi: TRIG_CTRL back to %#x, INTR_CTRL %#x\n",rd(0x84),rd(0x110));
    pageMap->release();
}
static void s9DsiProbe(void) {
    unsigned enabled=0;
    if(!PE_parse_boot_argn("s9dsi",&enabled,sizeof(enabled)) || !enabled)return;
    IODeviceMemory *range=IODeviceMemory::withRange(0x0ae94000,0x400);
    IOMemoryMap *map=range?range->map(kIOMapInhibitCache):nullptr;
    if(range)range->release();
    if(!map){IOLog("s9dsi: no mapping\n");return;}
    const uintptr_t dsi=map->getVirtualAddress();
    auto rd=[dsi](unsigned o){return *reinterpret_cast<volatile uint32_t *>(dsi+o);};
    const uint32_t ver=rd(0);
    IOLog("s9dsi: DSI0 version %#x (major %u minor %u step %u)\n",ver,ver>>28,(ver>>16)&0xfff,ver&0xffff);
    static const struct {const char *name;unsigned at;} regs[]={{"CTRL",0x04},{"STATUS0",0x08},{"CMD_DMA_CTRL",0x3c},
        {"CMD_CFG0",0x40},{"CMD_CFG1",0x44},{"DMA_BASE",0x48},{"DMA_LEN",0x4c},{"ACK_ERR_STATUS",0x68},{"TRIG_CTRL",0x84},
        {"LANE_CTRL",0xac},{"ERR_INT_MASK0",0x10c},{"INTR_CTRL",0x110},{"CLK_CTRL",0x11c}};
    for(const auto &r:regs)IOLog("s9dsi: %s (%#x) = %#x\n",r.name,r.at,rd(r.at));
    if(enabled>=2)s9DsiRead(dsi,enabled);
    map->release();
}
extern "C" void s9_backlight_probe(void);
extern "C" void s9_slpi_probe(void);
extern "C" void s9_bt_probe(void);
extern "C" void s9_amp_probe(void);
void native_legacy_display_late_probe(void) {
    // The owned AppleKeyStore first (KeyStoreProbe.cpp, offline-key-events=1 aks=1), whether or not a display is pending
    native_keystore_probe();
    // The HID input device (HidInputProbe.cpp, offline-hid-input=1 offline-hid-home=1)
    native_hid_input_probe();
    s9MdssProbe();
    s9DsiProbe();
    // Panel brightness (Sdm845BacklightProbe.cpp, s9backlight=1), after the DSI probe: both use DSI0's command page
    s9_backlight_probe();
    // The sensor co-processor, read only (Sdm845Slpi.cpp, s9slpi=1)
    s9_slpi_probe();
    // Bluetooth, read only (Sdm845Bluetooth.cpp, s9bt=1)
    s9_bt_probe();
    // The speaker amplifiers (Sdm845Audio.cpp, s9amp=1)
    s9_amp_probe();
    IOService *display=pendingLegacyDisplay;if(!display){native_legacy_display_checkpoint();return;}pendingLegacyDisplay=nullptr;
    native_legacy_surface_status=OSKextLoadKextWithIdentifier("com.apple.iokit.IOSurface");
    // The IOSurface root service: iOS and iPadOS name it IOCoreSurfaceRoot; macOS leaves it unnamed, so its name is its class,
    // IOSurfaceRoot. IONameMatch takes either.
    OSDictionary *matching=OSDictionary::withCapacity(1);
    {
        const OSObject *names[]={OSString::withCString("IOCoreSurfaceRoot"),OSString::withCString("IOSurfaceRoot")};
        OSArray *list=names[0] && names[1]?OSArray::withObjects(names,2):nullptr;
        if(!matching || !list || !matching->setObject(gIONameMatchKey,list))OSSafeReleaseNULL(matching);
        OSSafeReleaseNULL(list);
        for(const OSObject *name:names)if(name)name->release();
    }
    IOService *surface=matching?IOService::waitForMatchingService(matching,5000000000ULL):nullptr;
    native_legacy_surface_found=surface!=nullptr;OSSafeReleaseNULL(surface);OSSafeReleaseNULL(matching);
    PE_Video video={};
    if(!native_legacy_surface_status && native_legacy_surface_found && !PE_current_console(&video)
        && video.v_baseAddr && video.v_width && video.v_height && video.v_depth==32
        && !video.v_rotate && video.v_width<=16384 && video.v_height<=16384
        && video.v_rowBytes>=video.v_width*4 && video.v_rowBytes<=UINT64_MAX/video.v_height) {
        native_legacy_video_base=video.v_baseAddr;native_legacy_video_bytes=video.v_rowBytes*video.v_height;
        // A real firmware framebuffer resource, with addresses and extent
        // obtained from the actual GOP handoff. It has no invented compatible,
        // display list, panel timing, GPU/fence completion or vendor registers.
        // A plain service: an IOPlatformDevice expects the platform expert as its provider (compareName calls it), not the resources.
        native_legacy_stage=4;IOService *nub=new IOService;
        native_legacy_nub=(uintptr_t)nub;bool nubAttached=false,nubStarted=false,attached=false,started=false;
        IORegistryEntry *displayTreeParent=nullptr;bool dtAttached=false;
        IOService *parent=IOService::getResourceService();
        IODeviceMemory *memory=IODeviceMemory::withRange(video.v_baseAddr,video.v_rowBytes*video.v_height);
        OSArray *ranges=OSArray::withCapacity(1);
        if(nub && memory && ranges && parent && nub->init()) {
            ranges->setObject(memory);nub->setDeviceMemory(ranges);nub->setName("NativeGOPFramebuffer");
#if defined(XNU_TARGET_OS_OSX) && XNU_TARGET_OS_OSX
            // macOS: the panel's density (12.4 inch, 3048 x 2032: 294 dots per inch), which the framebuffer reports as its dot pitch
            // and turns into the display's physical size. Without one WindowServer saw a 0 x 0 inch panel and made the unscaled
            // 3048 x 2032 mode the default (macOS run40); with it the default is the 2x mode, 1524 x 1016 points.
            {
                const uint32_t dotsPerInch=294;
                if(OSData *pitch=OSData::withBytes(&dotsPerInch,sizeof(dotsPerInch))){nub->setProperty("dot-pitch",pitch);pitch->release();}
            }
#endif
            nubAttached=nub->attach(parent);if(nubAttached)nubStarted=nub->start(parent);
            if(nubStarted) {
                unsigned phase=0;PE_parse_boot_argn("offline-legacy-phase",&phase,sizeof(phase));
                if(phase==4) {
                    // This is the actually implemented GOP display subsystem,
                    // attached to its real firmware framebuffer memory resource.
                    // No Apple/vendor compatible or panel timing is supplied.
                    displayTreeParent=IORegistryEntry::fromPath("/arm-io",gIODTPlane);
                    const char type[]="display-subsystem";OSData *data=OSData::withBytes(type,sizeof(type));
                    if(displayTreeParent && data && nub->setProperty("device_type",data)) {
                        nub->setName("gop-display",gIODTPlane);dtAttached=nub->attachToParent(displayTreeParent,gIODTPlane);
                    }
                    OSSafeReleaseNULL(data);native_legacy_dt_attached=dtAttached;
                }
                if(phase==3) {
                    IOService *presenter=native_gop_presenter_create();bool presenterAttached=false;
                    if(presenter && presenter->init() && (presenterAttached=presenter->attach(nub)) && presenter->start(nub)) {
                        // Explicit own transport service only. The incomplete
                        // original framebuffer backend is never published.
                        activeGOPPresenter=presenter;activeGOPNub=nub;nub=nullptr;nubAttached=false;nubStarted=false;
                    } else {if(presenterAttached)presenter->detach(nub);OSSafeReleaseNULL(presenter);}
                } else {
                    SInt32 score=0;native_legacy_probe_match=(phase!=4 || dtAttached) && display->probe(nub,&score)==display;
                    if(native_legacy_probe_match)attached=display->attach(nub);
                    if(attached){native_legacy_stage=5;started=display->start(nub);native_legacy_start_result=started;}
                    if(started && phase==4) {
                        activeLegacyDisplay=display;activeGOPNub=nub;native_legacy_stage=10;
                        {
                            unsigned gpu=0;PE_parse_boot_argn("fb-gpu",&gpu,sizeof gpu);
                            if(gpu==1) {
                                IOService *handoff=native_gop_presenter_create();
                                // Not a child of the display subsystem's node: the original display code enumerates that node's children (int-075/077:
                                // SpringBoard found no display and crashed with the presenter attached there, registered or not).
                                IOService *home=IOService::getResourceService();
                                bool handoffAttached=false;
                                if(handoff && home)native_gop_presenter_set_source(handoff,nub);
                                if(handoff && home && handoff->init() && (handoffAttached=handoff->attach(home)) && handoff->start(home))gpuHandoffPresenter=handoff;
                                else {if(handoffAttached)handoff->detach(home);OSSafeReleaseNULL(handoff);}
                            }
                        }
                        finishUnitScalePolicy(true);
                        OSSafeReleaseNULL(displayTreeParent);
                        {thread_t monitor=nullptr;if(kernel_thread_start(s9DisplayMonitor,nullptr,&monitor)==KERN_SUCCESS)thread_deallocate(monitor);}
                        native_legacy_display_checkpoint();return;
                    }
                }
            }
        }
        native_legacy_stage=6;finishUnitScalePolicy(false);
        if(started)display->stop(nub);if(attached)display->detach(nub);
        if(dtAttached)nub->detachFromParent(displayTreeParent,gIODTPlane);
        if(nubStarted)nub->stop(parent);if(nubAttached)nub->detach(parent);
        OSSafeReleaseNULL(ranges);OSSafeReleaseNULL(memory);OSSafeReleaseNULL(nub);
        OSSafeReleaseNULL(displayTreeParent);
    }
    native_legacy_stage=7;display->release();native_legacy_released=1;native_legacy_stage=8;
    native_legacy_display_checkpoint();
}
}
