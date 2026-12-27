// s9als: the phone's ambient light sensor for iOS's auto-brightness.
//
//   s9als [-v] [-i MS]     run as a daemon: poll sysctl debug.s9lux every MS ms (default 250) and send each new sample
//   s9als -r               print one reading of debug.s9lux and exit
//
// The S9+'s light sensor (TMD4906) sits behind the Snapdragon sensor DSP (SLPI). Sdm845Slpi.cpp (s9slpi=4) runs the DSP, its
// registry (FastRPC) and a SEE client that streams "ambient_light" samples, and publishes the latest as sysctl debug.s9lux
// { lux in thousandths, sample count, uptime ns }. This tool turns that into what CoreBrightness takes from a real iPad's ALS:
// a HID event service whose DeviceUsagePairs hold { DeviceUsagePage 0xff00, DeviceUsage 4 } (+[CBALSNode matchingCriteria]
// in 24B156 also takes the HID sensor page's 0x20/0x41), "Built-In" true, sending kIOHIDEventTypeAmbientLightSensor events.
// -[CBALSEvent initWithHIDEvent:andService:] reads the lux from the event's level (field 0xc0000) when the service doesn't
// report float lux, and the colour path only when field 0xc0006 is 1, so an event made with the level alone is a full sample.
//
// The service is a HIDVirtualEventService (HID.framework): hidd hosts it like a kernel service and asks this process for its
// properties (propertyForKey:forService:) and its last event (copyEventMatching:forService:). Its entitlements are in
// scripts/build-devtools-ios.py.
#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <getopt.h>
#include <mach/mach_time.h>
#include <stdio.h>
#include <sys/sysctl.h>

typedef struct __IOHIDEvent *IOHIDEventRef;
static IOHIDEventRef (*CreateALSEvent)(CFAllocatorRef, uint64_t, int32_t, uint32_t);

// HIDVirtualEventService's methods (24B156's HID.framework; the class is looked up at run time)
@interface NSObject (S9VirtualService)
- (void)setDelegate:(id)delegate;
- (void)setDispatchQueue:(dispatch_queue_t)queue;
- (void)activate;
- (BOOL)dispatchEvent:(id)event;
- (uint64_t)serviceID;
@end

struct S9Lux {uint32_t milli, events; uint64_t ns;};
static int readLux(struct S9Lux *out) {
    size_t len = sizeof *out;
    return sysctlbyname("debug.s9lux", out, &len, NULL, 0) == 0 && len == sizeof *out ? 0 : -1;
}

@interface S9ALS : NSObject
@property (nonatomic) int32_t lux;
@property (nonatomic) BOOL verbose;
@property (nonatomic, strong) NSDictionary *properties;
@end

@implementation S9ALS
- (instancetype)init {
    if ((self = [super init])) {
        NSDictionary *pair = @{@"DeviceUsagePage": @0xff00, @"DeviceUsage": @4};
        _properties = @{
            @"PrimaryUsagePage": @0xff00, @"PrimaryUsage": @4, @"DeviceUsagePairs": @[pair],
            @"Built-In": @YES, @"Transport": @"SPU", @"Product": @"S9 ALS (TMD4906 via SLPI)", @"Manufacturer": @"UniXNU",
            @"ALSSensorType": @0, @"Placement": @0, @"Orientation": @0, @"SensorLocation": @0,
            @"ReportInterval": @250000,
        };
    }
    return self;
}
- (id)makeEvent {
    IOHIDEventRef e = CreateALSEvent(kCFAllocatorDefault, mach_absolute_time(), self.lux, 0);
    return e ? CFBridgingRelease(e) : nil;
}
// HIDVirtualEventServiceDelegate, as 24B156's HID.framework calls it (___HIDVirtualServiceCopyPropertyCallback etc.)
- (id)propertyForKey:(NSString *)key forService:(id)service {
    (void)service;
    id value = self.properties[key];
    if (self.verbose) printf("s9als: property %s -> %s\n", key.UTF8String, value ? [[value description] UTF8String] : "(none)");
    return value;
}
- (BOOL)setProperty:(id)value forKey:(NSString *)key forService:(id)service {
    (void)service;
    if (self.verbose) printf("s9als: set %s = %s\n", key.UTF8String, [[value description] UTF8String]);
    return YES;
}
- (id)copyEventMatching:(NSDictionary *)matching forService:(id)service {
    (void)matching; (void)service;
    return [self makeEvent];
}
- (BOOL)setOutputEvent:(id)event forService:(id)service {
    (void)event; (void)service;
    return NO;
}
- (void)notification:(NSInteger)type withProperty:(NSDictionary *)property forService:(id)service {
    (void)service;
    if (self.verbose) printf("s9als: notification %ld %s\n", (long)type, property ? [[property description] UTF8String] : "");
}
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        int interval = 250, once = 0, verbose = 0, c;
        while ((c = getopt(argc, argv, "vri:")) != -1) {
            if (c == 'v') verbose = 1;
            else if (c == 'r') once = 1;
            else if (c == 'i') interval = atoi(optarg) > 20 ? atoi(optarg) : 20;
            else {fprintf(stderr, "usage: s9als [-v] [-i MS] | -r\n"); return 2;}
        }
        struct S9Lux now = {0, 0, 0};
        if (readLux(&now)) {fprintf(stderr, "s9als: no sysctl debug.s9lux (boot with s9slpi=4)\n"); return 1;}
        if (once) {printf("%u.%03u lux, %u samples, last at %llu ms\n", now.milli / 1000, now.milli % 1000, now.events,
                          (unsigned long long)(now.ns / 1000000)); return 0;}
        void *iokit = dlopen("/System/Library/Frameworks/IOKit.framework/IOKit", RTLD_NOW);
        CreateALSEvent = iokit ? dlsym(iokit, "IOHIDEventCreateAmbientLightSensorEvent") : NULL;
        void *hid = dlopen("/System/Library/PrivateFrameworks/HID.framework/HID", RTLD_NOW);
        Class serviceClass = hid ? NSClassFromString(@"HIDVirtualEventService") : Nil;
        if (!CreateALSEvent || !serviceClass) {fprintf(stderr, "s9als: IOHIDEventCreateAmbientLightSensorEvent or HIDVirtualEventService missing\n"); return 1;}

        S9ALS *als = [S9ALS new];
        als.verbose = verbose;
        als.lux = (int32_t)((now.milli + 500) / 1000);
        dispatch_queue_t queue = dispatch_queue_create("s9als", DISPATCH_QUEUE_SERIAL);
        NSObject *service = [serviceClass new];
        [service setDelegate:(id)als];
        [service setDispatchQueue:queue];
        [service activate];
        printf("s9als: ALS service %#llx up, %d lux, polling every %d ms\n", (unsigned long long)[service serviceID], als.lux, interval);
        fflush(stdout);

        __block uint32_t seen = now.events, sent = 0;
        dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, queue);
        dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, 0), (uint64_t)interval * NSEC_PER_MSEC, NSEC_PER_MSEC);
        dispatch_source_set_event_handler(timer, ^{
            struct S9Lux s;
            if (readLux(&s) || s.events == seen) return;
            seen = s.events;
            als.lux = (int32_t)((s.milli + 500) / 1000);
            id event = [als makeEvent];
            BOOL ok = event && [service dispatchEvent:event];
            if (verbose || ++sent <= 5 || !(sent % 500)) {
                printf("s9als: %d lux (sample %u) sent%s\n", als.lux, s.events, ok ? "" : ", refused");
                fflush(stdout);
            }
        });
        dispatch_resume(timer);
        dispatch_main();
    }
}
