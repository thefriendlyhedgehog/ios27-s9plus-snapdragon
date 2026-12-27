// s9net: hand Sdm845Wifi's DHCP lease to configd, so iOS routes and resolves through s9wl0 (s9wifi=6).
//
//   s9net        publish /private/var/s9dev/run/wifi.lease (if, addr, mask, router, dns) as the service "s9wl0" in configd's
//                dynamic store: State:/Network/Service/s9wl0/IPv4 and /DNS, and the interface's link as active. configd's IPMonitor
//                then ranks it, makes it primary when nothing else is, and sets the default route and the resolver from it.
//   s9net -s     what configd made of it: the primary interface's name, and whether a router and DNS servers are set (counts only)
//   s9net -r     remove what s9net published
//
// The driver joins and leases on its own and writes the lease file (root, mode 600); this only tells configd. Addresses are never
// printed. SCDynamicStore has no iOS headers, so its functions are looked up at run time; the entitlement
// com.apple.SystemConfiguration.SCDynamicStore-write-access lets configd take the writes (scripts/build-devtools-ios.py).
#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

typedef const struct __SCDynamicStore *SCDynamicStoreRef;
static SCDynamicStoreRef (*pCreate)(CFAllocatorRef, CFStringRef, void *, void *);
static Boolean (*pSetValue)(SCDynamicStoreRef, CFStringRef, CFPropertyListRef);
static Boolean (*pRemoveValue)(SCDynamicStoreRef, CFStringRef);
static CFPropertyListRef (*pCopyValue)(SCDynamicStoreRef, CFStringRef);
static int (*pError)(void);

static NSString *const kService = @"s9wl0";
static NSString *const kLeasePath = @"/private/var/s9dev/run/wifi.lease";

static bool load(void)
{
    void *sc = dlopen("/System/Library/Frameworks/SystemConfiguration.framework/SystemConfiguration", RTLD_NOW);
    if (!sc)
        return false;
    pCreate = dlsym(sc, "SCDynamicStoreCreate");
    pSetValue = dlsym(sc, "SCDynamicStoreSetValue");
    pRemoveValue = dlsym(sc, "SCDynamicStoreRemoveValue");
    pCopyValue = dlsym(sc, "SCDynamicStoreCopyValue");
    pError = dlsym(sc, "SCError");
    return pCreate && pSetValue && pRemoveValue && pCopyValue;
}

static NSDictionary *readLease(void)
{
    NSString *text = [NSString stringWithContentsOfFile:kLeasePath encoding:NSUTF8StringEncoding error:nil];
    if (!text.length)
        return nil;
    NSMutableDictionary *lease = [NSMutableDictionary dictionary];
    for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
        NSRange eq = [line rangeOfString:@"="];
        if (eq.location != NSNotFound)
            lease[[line substringToIndex:eq.location]] = [line substringFromIndex:eq.location + 1];
    }
    return lease[@"addr"] && lease[@"if"] ? lease : nil;
}

static bool set(SCDynamicStoreRef store, NSString *key, NSDictionary *value)
{
    if (pSetValue(store, (__bridge CFStringRef) key, (__bridge CFPropertyListRef) value))
        return true;
    printf("s9net: %s not taken (SCError %d)\n", key.UTF8String, pError ? pError() : -1);
    return false;
}

static int status(SCDynamicStoreRef store)
{
    NSDictionary *ipv4 = CFBridgingRelease(pCopyValue(store, CFSTR("State:/Network/Global/IPv4")));
    NSDictionary *dns = CFBridgingRelease(pCopyValue(store, CFSTR("State:/Network/Global/DNS")));
    NSDictionary *ours = CFBridgingRelease(pCopyValue(store, (__bridge CFStringRef)
                                                       [NSString stringWithFormat:@"State:/Network/Service/%@/IPv4", kService]));
    printf("s9net: our service %s; primary interface %s, router %s; DNS servers %lu\n", ours ? "published" : "absent",
           [ipv4[@"PrimaryInterface"] UTF8String] ?: "none", ipv4[@"Router"] ? "set" : "not set",
           (unsigned long) [dns[@"ServerAddresses"] count]);
    return ipv4[@"PrimaryInterface"] ? 0 : 1;
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        if (!load()) {
            printf("s9net: SCDynamicStore functions not found\n");
            return 2;
        }
        SCDynamicStoreRef store = pCreate(NULL, CFSTR("s9net"), NULL, NULL);
        if (!store) {
            printf("s9net: no session with configd (SCError %d)\n", pError ? pError() : -1);
            return 2;
        }
        NSString *base = [NSString stringWithFormat:@"State:/Network/Service/%@", kService];
        NSString *link = [NSString stringWithFormat:@"State:/Network/Interface/%@/Link", kService];
        if (argc == 2 && !strcmp(argv[1], "-s"))
            return status(store);
        if (argc == 2 && !strcmp(argv[1], "-r")) {
            for (NSString *key in @[[base stringByAppendingString:@"/IPv4"], [base stringByAppendingString:@"/DNS"], link])
                pRemoveValue(store, (__bridge CFStringRef) key);
            printf("s9net: removed\n");
            return 0;
        }
        if (argc != 1) {
            fprintf(stderr, "usage: s9net [-s | -r]\n");
            return 2;
        }
        NSDictionary *lease = readLease();
        if (!lease) {
            printf("s9net: no lease in %s\n", kLeasePath.UTF8String);
            return 1;
        }
        NSString *ifname = lease[@"if"];
        NSMutableDictionary *ipv4 = [@{@"Addresses": @[lease[@"addr"]], @"InterfaceName": ifname, @"ConfigMethod": @"DHCP"} mutableCopy];
        if ([lease[@"mask"] length])
            ipv4[@"SubnetMasks"] = @[lease[@"mask"]];
        if ([lease[@"router"] length])
            ipv4[@"Router"] = lease[@"router"];
        NSArray *servers = [lease[@"dns"] length] ? [lease[@"dns"] componentsSeparatedByString:@","] : @[];
        bool ok = set(store, link, @{@"Active": @YES});
        ok = set(store, [base stringByAppendingString:@"/IPv4"], ipv4) && ok;
        if (servers.count)
            ok = set(store, [base stringByAppendingString:@"/DNS"], @{@"ServerAddresses": servers, @"InterfaceName": ifname}) && ok;
        printf("s9net: published %s (%s router, %lu DNS servers): %s\n", ifname.UTF8String, ipv4[@"Router"] ? "with" : "no",
               (unsigned long) servers.count, ok ? "ok" : "partly refused");
        sleep(2);   // IPMonitor works on the change; then say what it made of it
        status(store);
        return ok ? 0 : 1;
    }
}
