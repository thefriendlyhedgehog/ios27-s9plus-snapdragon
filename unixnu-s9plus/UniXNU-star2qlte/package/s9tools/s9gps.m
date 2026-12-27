// s9gps: the phone's GPS for iOS's Location Services.
//
//   s9gps [-v]            run as a daemon: read sysctl debug.s9gps once a second and hand each new fix to locationd
//   s9gps -r              print the GPS's state (satellites, reports, the fix's age and accuracy; never where it is) and exit
//   s9gps -t LAT,LON      hand locationd that place, once a second, until stopped: tests the iOS half with no satellite heard
//
// The S9+'s GPS is in the Snapdragon's modem. Sdm845Slpi.cpp (s9mss=8) starts it over QMI LOC and publishes its latest fix as
// sysctl debug.s9gps, which only root can read. Apple's gpsd speaks to Apple's own GPS chip, so this tool uses the door locationd
// has for Xcode's simulated locations instead: CLSimulationManager, XPC service com.apple.locationd.simulation, entitlement
// com.apple.locationd.simulation. Apps then get the fix under iOS's usual location permissions; CLLocation.sourceInformation says
// isSimulatedBySoftware. A fix older than 30 s ends the simulation, so iOS never goes on showing an old place as the current one.
#import <CoreLocation/CoreLocation.h>
#import <Foundation/Foundation.h>
#include <errno.h>
#include <getopt.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/sysctl.h>
#include <time.h>

// CoreLocation's CLSimulationManager (24B156; looked up at run time)
@interface NSObject (S9SimulationManager)
- (void)appendSimulatedLocation:(CLLocation *)location;
- (void)clearSimulatedLocations;
- (void)flush;
- (void)startLocationSimulation;
- (void)stopLocationSimulation;
@end

struct S9Gps {                          // as in Sdm845Slpi.cpp
    uint32_t size, fixes;
    uint64_t ns;
    double lat, lon;
    uint64_t utcMs;
    float horUnc, alt, vertUnc, speed, speedUnc, heading, headingUnc;
    uint32_t have, reports, lastStatus, searched, heard;
};
static int readGps(struct S9Gps *out) {
    size_t len = sizeof *out;
    if (sysctlbyname("debug.s9gps", out, &len, NULL, 0)) return errno;
    return len == sizeof *out && out->size == sizeof *out ? 0 : EPROTO;
}
static double ageOf(const struct S9Gps *g) {
    const uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    return now > g->ns ? (double)(now - g->ns) / 1e9 : 0;
}
static CLLocation *locationOf(const struct S9Gps *g) {
    const uint32_t have = g->have;
    return [[CLLocation alloc] initWithCoordinate:CLLocationCoordinate2DMake(g->lat, g->lon)
                                         altitude:have & 1 ? g->alt : 0
                               horizontalAccuracy:g->horUnc
                                 verticalAccuracy:have & 1 && g->vertUnc > 0 ? g->vertUnc : -1
                                           course:have & 8 && g->heading >= 0 ? fmod(g->heading, 360) : -1
                                   courseAccuracy:have & 16 ? g->headingUnc : -1
                                            speed:have & 2 && g->speed >= 0 ? g->speed : -1
                                    speedAccuracy:have & 4 ? g->speedUnc : -1
                                        timestamp:[NSDate dateWithTimeIntervalSinceNow:-ageOf(g)]];
}

int main(int argc, char **argv) {
    @autoreleasepool {
        int once = 0, verbose = 0, test = 0, c;
        double lat = 0, lon = 0;
        while ((c = getopt(argc, argv, "vrt:")) != -1) {
            if (c == 'v') verbose = 1;
            else if (c == 'r') once = 1;
            else if (c == 't' && sscanf(optarg, "%lf,%lf", &lat, &lon) == 2 && fabs(lat) <= 90 && fabs(lon) <= 180) test = 1;
            else {fprintf(stderr, "usage: s9gps [-v] | -r | -t LAT,LON\n"); return 2;}
        }
        struct S9Gps g = {0};
        const int error = test ? 0 : readGps(&g);
        if (error) {
            fprintf(stderr, "s9gps: sysctl debug.s9gps: %s\n", error == ENOENT ? "not there (boot with s9mss=8)" : strerror(error));
            return 1;
        }
        if (once) {
            printf("%u satellites listed, %u heard; %u position reports, last status %u; %u fixes\n", g.searched, g.heard, g.reports, g.lastStatus, g.fixes);
            if (g.fixes) printf("last fix %.0f s ago, good to %.0f m\n", ageOf(&g), g.horUnc);
            return 0;
        }
        Class managerClass = NSClassFromString(@"CLSimulationManager");
        NSObject *manager = [managerClass new];
        if (!manager) {fprintf(stderr, "s9gps: no CLSimulationManager in CoreLocation\n"); return 1;}
        // ending the simulation on the way out, or locationd would keep the last place
        dispatch_queue_t queue = dispatch_queue_create("s9gps", DISPATCH_QUEUE_SERIAL);
        static dispatch_source_t ends[3];
        const int signals[3] = {SIGTERM, SIGINT, SIGHUP};
        for (int i = 0; i < 3; i++) {
            signal(signals[i], SIG_IGN);
            ends[i] = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, (uintptr_t)signals[i], 0, queue);
            dispatch_source_set_event_handler(ends[i], ^{
                [manager stopLocationSimulation];
                [manager clearSimulatedLocations];
                [manager flush];
                usleep(300000);
                exit(0);
            });
            dispatch_resume(ends[i]);
        }
        printf("s9gps: %s\n", test ? "sending the test place" : "waiting for fixes");
        fflush(stdout);

        __block uint32_t seen = 0, sent = 0;
        __block BOOL running = NO;
        dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, queue);
        dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, 0), NSEC_PER_SEC, NSEC_PER_SEC / 20);
        dispatch_source_set_event_handler(timer, ^{
            struct S9Gps now = {0};
            if (test) {
                now.fixes = seen + 1;
                now.ns = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
                now.lat = lat; now.lon = lon; now.horUnc = 10;
            } else if (readGps(&now)) return;
            if (!now.fixes || ageOf(&now) > 30) {
                if (!running) return;
                running = NO;
                [manager stopLocationSimulation];
                [manager clearSimulatedLocations];
                [manager flush];
                printf("s9gps: no fix for 30 s, stopped\n");
                fflush(stdout);
                return;
            }
            if (now.fixes == seen) return;
            seen = now.fixes;
            [manager clearSimulatedLocations];
            [manager appendSimulatedLocation:locationOf(&now)];
            [manager flush];
            [manager startLocationSimulation];   // every time: locationd ignores it while running, and needs it after a restart of its own
            running = YES;
            if (verbose || ++sent <= 5 || !(sent % 500)) {
                printf("s9gps: fix %u sent, good to %.0f m, %u satellites heard\n", now.fixes, now.horUnc, now.heard);
                fflush(stdout);
            }
        });
        dispatch_resume(timer);
        dispatch_main();
    }
}
