// s9open: open an app or a URL from the debug shell, so an app can be tested with no finger on the panel.
//
//   s9open BUNDLE-ID      open that app (FrontBoard's system service first, then LaunchServices), e.g. com.apple.Preferences
//   s9open -u URL         open a URL (LaunchServices), e.g. https://example.com in Safari
//   s9open -l             list the installed apps a person sees: bundle ID, then name
//
// Exit 0 when the request was accepted; the app itself may still fail to start (read the log, s9klog, and the panel, fb-shot.sh).
// FrontBoardServices and the LaunchServices workspace are private, so the classes are looked up at run time. Signed with the
// launch entitlements jailbreak tools use for the same (scripts/build-devtools-ios.py).
#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

@protocol S9Workspace
+ (id)defaultWorkspace;
- (BOOL)openApplicationWithBundleID:(NSString *)bundleID;
- (BOOL)openSensitiveURL:(NSURL *)url withOptions:(NSDictionary *)options;
- (BOOL)openURL:(NSURL *)url;
- (NSArray *)allInstalledApplications;
@end

@protocol S9AppProxy
- (NSString *)applicationIdentifier;
- (NSString *)localizedName;
- (NSString *)applicationType;
- (NSArray *)appTags;
@end

@protocol S9SystemService
+ (id)sharedService;
- (void)openApplication:(NSString *)bundleID options:(NSDictionary *)options withResult:(void (^)(NSError *))result;
@end

static id<S9Workspace> workspace(void)
{
    dlopen("/System/Library/Frameworks/MobileCoreServices.framework/MobileCoreServices", RTLD_NOW);
    Class c = NSClassFromString(@"LSApplicationWorkspace");
    return c ? [(id<S9Workspace>)c defaultWorkspace] : nil;
}

static int openWithFrontBoard(NSString *bundleID)
{
    if (!dlopen("/System/Library/PrivateFrameworks/FrontBoardServices.framework/FrontBoardServices", RTLD_NOW))
        return -1;
    Class c = NSClassFromString(@"FBSSystemService");
    id<S9SystemService> service = c ? [(id<S9SystemService>)c sharedService] : nil;
    if (!service)
        return -1;
    __block int status = -2;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    // FBSOpenApplicationOptionKeyUnlockDevice: open even with the lock screen up (there's no passcode).
    NSDictionary *options = @{@"__UnlockDevice": @YES, @"__ActivateSuspended": @NO};
    [service openApplication:bundleID options:options withResult:^(NSError *error) {
        if (error)
            printf("s9open: FrontBoard: %s\n", error.description.UTF8String);
        status = error ? 1 : 0;
        dispatch_semaphore_signal(done);
    }];
    if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_SEC)) != 0) {
        printf("s9open: FrontBoard: no answer in 20 s\n");
        return 1;
    }
    return status;
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        if (argc == 2 && !strcmp(argv[1], "-l")) {
            NSArray *apps = [workspace() allInstalledApplications];
            unsigned n = 0;
            for (id<S9AppProxy> app in apps) {
                if ([[app appTags] containsObject:@"hidden"])
                    continue;
                printf("%s\t%s\t%s\n", app.applicationIdentifier.UTF8String, app.localizedName.UTF8String ?: "",
                       app.applicationType.UTF8String ?: "");
                n++;
            }
            printf("s9open: %u apps\n", n);
            return 0;
        }
        if (argc == 3 && !strcmp(argv[1], "-u")) {
            NSURL *url = [NSURL URLWithString:@(argv[2])];
            id<S9Workspace> ws = workspace();
            if (!url || !ws) {
                printf("s9open: bad URL or no LaunchServices\n");
                return 2;
            }
            BOOL ok = [ws openSensitiveURL:url withOptions:@{@"__UnlockDevice": @YES}] || [ws openURL:url];
            printf("s9open: %s %s\n", argv[2], ok ? "opened" : "refused");
            return ok ? 0 : 1;
        }
        if (argc != 2 || argv[1][0] == '-') {
            fprintf(stderr, "usage: s9open BUNDLE-ID | -u URL | -l\n");
            return 2;
        }
        NSString *bundleID = @(argv[1]);
        int status = openWithFrontBoard(bundleID);
        if (status == 0) {
            printf("s9open: %s opened (FrontBoard)\n", argv[1]);
            return 0;
        }
        BOOL ok = [workspace() openApplicationWithBundleID:bundleID];
        printf("s9open: %s %s (LaunchServices)\n", argv[1], ok ? "opened" : "refused");
        return ok ? 0 : 1;
    }
}
