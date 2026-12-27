// s9loc: does iOS hand out a location? Asks CoreLocation as a system service would and never prints where the phone is.
//
//   s9loc [-w SECONDS] [LAT,LON]    wait (default 20 s) for a location no older than 10 s; print its accuracy, its age, whether it
//                                   is marked as simulated and, given LAT,LON, how far from there it is. Exit 0 if one came.
//
// It borrows /System/Library/LocationBundles/TimeZone.bundle (a CLSystemService) with com.apple.locationd.effective_bundle, as
// iOS's daemons do, so there is no permission question on the screen. For checking s9gps (experiments/modem/gps-ios.sh).
#import <CoreLocation/CoreLocation.h>
#import <Foundation/Foundation.h>
#include <getopt.h>
#include <stdio.h>
#include <string.h>

@interface CLLocationManager (S9Private)
- (instancetype)initWithEffectiveBundlePath:(NSString *)path delegate:(id<CLLocationManagerDelegate>)delegate onQueue:(dispatch_queue_t)queue;
@end

@interface S9Receiver : NSObject <CLLocationManagerDelegate>
@property (nonatomic, strong) dispatch_semaphore_t got;
@property (nonatomic, strong) CLLocation *target;
@end
@implementation S9Receiver
- (void)locationManagerDidChangeAuthorization:(CLLocationManager *)manager {
    printf("s9loc: authorization %d (3 = always)\n", (int)manager.authorizationStatus);
    fflush(stdout);
}
- (void)locationManager:(CLLocationManager *)manager didUpdateLocations:(NSArray<CLLocation *> *)locations {
    (void)manager;
    CLLocation *l = locations.lastObject;
    const double age = -l.timestamp.timeIntervalSinceNow;
    printf("s9loc: a location %.0f s old, good to %.0f m, %s", age, l.horizontalAccuracy,
           l.sourceInformation.isSimulatedBySoftware ? "marked simulated" : "not marked simulated");
    if (self.target) printf(", %.0f m from the place given", [l distanceFromLocation:self.target]);
    printf("%s\n", age > 10 ? " (too old, waiting on)" : "");
    fflush(stdout);
    if (age <= 10) dispatch_semaphore_signal(self.got);
}
- (void)locationManager:(CLLocationManager *)manager didFailWithError:(NSError *)error {
    (void)manager;
    printf("s9loc: error %s %ld\n", error.domain.UTF8String, (long)error.code);
    fflush(stdout);
}
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        int wait = 20, c;
        double lat, lon;
        while ((c = getopt(argc, argv, "w:")) != -1) {
            if (c == 'w' && atoi(optarg) > 0) wait = atoi(optarg);
            else {fprintf(stderr, "usage: s9loc [-w SECONDS] [LAT,LON]\n"); return 2;}
        }
        S9Receiver *receiver = [S9Receiver new];
        receiver.got = dispatch_semaphore_create(0);
        if (optind < argc) {
            if (sscanf(argv[optind], "%lf,%lf", &lat, &lon) != 2) {fprintf(stderr, "s9loc: LAT,LON expected\n"); return 2;}
            receiver.target = [[CLLocation alloc] initWithLatitude:lat longitude:lon];
        }
        printf("s9loc: Location Services %s\n", [CLLocationManager locationServicesEnabled] ? "on" : "off");
        fflush(stdout);
        CLLocationManager *manager = [[CLLocationManager alloc] initWithEffectiveBundlePath:@"/System/Library/LocationBundles/TimeZone.bundle"
                                                                                  delegate:receiver
                                                                                   onQueue:dispatch_queue_create("s9loc", DISPATCH_QUEUE_SERIAL)];
        manager.desiredAccuracy = kCLLocationAccuracyBest;
        [manager startUpdatingLocation];
        const long late = dispatch_semaphore_wait(receiver.got, dispatch_time(DISPATCH_TIME_NOW, (int64_t)wait * NSEC_PER_SEC));
        [manager stopUpdatingLocation];
        if (late) printf("s9loc: no current location in %d s\n", wait);
        return late ? 1 : 0;
    }
}
