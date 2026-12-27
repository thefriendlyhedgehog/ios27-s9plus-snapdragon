// s9jit: does JavaScriptCore's JIT run on UniXNU's iOS 27 (M8, docs/ios26-27.md "M8 status")?
//
//   s9jit [ROUNDS]            (default 12)
//
// The Kryo 385 has no APRR/SPRR, so JSC takes its separated W^X heap (initializeJITPageReservation in 24B156: mach_vm_remap of
// an RW alias, the RX region vm_protect'ed, an execute-only write thunk stored at g_config+0x358). Its assembler is ARM64E, so
// JIT code holds non-hint PAC words that the A75 doesn't have; the page-in rewrite never sees JIT pages, and only the EL0 trap
// handler (s9-pac-trap-emulate.patch, kern.s9_pac.traps) can run them. This tool runs hot loops long enough for the baseline,
// DFG and FTL tiers, checks every result against C, times each round, and reports:
//   - kern.s9_pac.traps before and after (a JIT that runs through traps shows a large count),
//   - the JIT's memory (VM_MEMORY_JAVASCRIPT_JIT_EXECUTABLE_ALLOCATOR regions and their protections),
//   - a SIGILL, SIGSEGV or SIGBUS with its PC and, if readable, the word there.
// Signed with dynamic-codesigning (build-devtools-ios.py), which JSC and the kernel's MAP_JIT both require.
#import <Foundation/Foundation.h>
#import <JavaScriptCore/JavaScriptCore.h>
#include <dlfcn.h>
#include <errno.h>
#include <mach/mach.h>
#include <sys/mman.h>
// SecTask is SPI in the iOS SDK (Security.framework exports it; WTF::hasEntitlement uses it).
typedef struct __SecTask *SecTaskRef;
extern SecTaskRef SecTaskCreateFromSelf(CFAllocatorRef);
extern CFTypeRef SecTaskCopyValueForEntitlement(SecTaskRef, CFStringRef, CFErrorRef *);
#include <mach/mach_time.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/ucontext.h>
#include <unistd.h>

#ifndef VM_MEMORY_JAVASCRIPT_JIT_EXECUTABLE_ALLOCATOR
#define VM_MEMORY_JAVASCRIPT_JIT_EXECUTABLE_ALLOCATOR 64
#endif

static uint64_t traps(void)
{
    uint64_t v = 0;
    size_t n = sizeof v;
    if (sysctlbyname("kern.s9_pac.traps", &v, &n, NULL, 0) != 0)
        return UINT64_MAX;
    return v;
}

static void put(const char *s) { write(2, s, strlen(s)); }

static void puthex(uint64_t v)
{
    char b[19] = "0x";
    for (int i = 0; i < 16; i++)
        b[2 + i] = "0123456789abcdef"[(v >> (60 - 4 * i)) & 0xf];
    b[18] = 0;
    put(b);
}

static void fault(int sig, siginfo_t *info, void *uc_)
{
    ucontext_t *uc = uc_;
    uint64_t pc = uc && uc->uc_mcontext ? uc->uc_mcontext->__ss.__pc : 0;
    put(sig == SIGILL ? "s9jit: SIGILL" : sig == SIGSEGV ? "s9jit: SIGSEGV" : "s9jit: SIGBUS");
    put(" pc ");
    puthex(pc);
    put(" addr ");
    puthex((uint64_t)info->si_addr);
    // The word at the PC, if the page is readable (the write thunk's page is execute-only).
    uint32_t word = 0;
    vm_size_t got = 0;
    if (pc && vm_read_overwrite(mach_task_self(), pc, 4, (vm_address_t)&word, &got) == KERN_SUCCESS && got == 4) {
        put(" word ");
        puthex(word);
    } else {
        put(" word unreadable");
    }
    put("\n");
    _exit(128 + sig);
}

static void jitRegions(const char *when)
{
    vm_address_t addr = 0;
    unsigned count = 0;
    for (;;) {
        vm_size_t size = 0;
        natural_t depth = 1;
        vm_region_submap_info_data_64_t info;
        mach_msg_type_number_t n = VM_REGION_SUBMAP_INFO_COUNT_64;
        if (vm_region_recurse_64(mach_task_self(), &addr, &size, &depth, (vm_region_recurse_info_t)&info, &n) != KERN_SUCCESS)
            break;
        const bool exec_anon = ((info.protection | info.max_protection) & VM_PROT_EXECUTE) && !info.is_submap &&
                               info.share_mode != SM_COW && info.share_mode != SM_TRUESHARED && addr < 0x180000000ull;
        if (exec_anon && info.user_tag != VM_MEMORY_JAVASCRIPT_JIT_EXECUTABLE_ALLOCATOR)
            printf("s9jit: %s: executable region +%#lx tag %u share %u prot %d max %d\n", when, size, info.user_tag,
                   info.share_mode, info.protection, info.max_protection);
        if (info.user_tag == VM_MEMORY_JAVASCRIPT_JIT_EXECUTABLE_ALLOCATOR) {
            if (count++ < 8)
                printf("s9jit: %s: JIT region %#lx +%#lx prot %c%c%c max %c%c%c\n", when, addr, size,
                       info.protection & VM_PROT_READ ? 'r' : '-', info.protection & VM_PROT_WRITE ? 'w' : '-',
                       info.protection & VM_PROT_EXECUTE ? 'x' : '-', info.max_protection & VM_PROT_READ ? 'r' : '-',
                       info.max_protection & VM_PROT_WRITE ? 'w' : '-', info.max_protection & VM_PROT_EXECUTE ? 'x' : '-');
        }
        addr += size;
    }
    printf("s9jit: %s: %u JIT regions\n", when, count);
}

// Why the JIT might be off (m4-ios27-g4jit: no JIT region, no traps, interpreter times): does the kernel give this process
// dynamic-codesigning, does a MAP_JIT mapping succeed, and what JSC's own config says (WTF's g_config, exported; +0x301 is the
// byte initializeJITPageReservation tests first and skips the JIT on, +0x304 useFastJITPermissions, +0x358 jitWriteSeparateHeaps).
static void diagnose(const char *when)
{
    if (!strcmp(when, "start")) {
        SecTaskRef task = SecTaskCreateFromSelf(NULL);
        CFTypeRef v = task ? SecTaskCopyValueForEntitlement(task, CFSTR("dynamic-codesigning"), NULL) : NULL;
        printf("s9jit: entitlement dynamic-codesigning: %s\n", v == kCFBooleanTrue ? "true" : v ? "set, not true" : "absent");
        if (v) CFRelease(v);
        if (task) CFRelease(task);
    }
    // A plain MAP_JIT map, after JSC has made (or failed to make) its own reservation.
    if (!strcmp(when, "end")) {
        void *p = mmap(NULL, 0x4000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
        printf("s9jit: mmap MAP_JIT rwx 16 KiB at the end: %s (errno %d)\n",
               p == MAP_FAILED ? "refused" : "ok", p == MAP_FAILED ? errno : 0);
        if (p != MAP_FAILED) munmap(p, 0x4000);
    }
    const uint8_t *cfg = dlsym(RTLD_DEFAULT, "g_config");
    if (!cfg) {
        printf("s9jit: %s: g_config not found\n", when);
        return;
    }
    if (!strcmp(when, "start")) {
        Dl_info di;
        if (dladdr(cfg, &di) && di.dli_fname)
            printf("s9jit: g_config is in %s, +%#lx\n", di.dli_fname, (unsigned long)((uintptr_t)cfg - (uintptr_t)di.dli_fbase));
    }
    printf("s9jit: %s: g_config+0x300 %02x %02x %02x %02x %02x %02x %02x %02x, +0x358 %s\n", when, cfg[0x300], cfg[0x301],
           cfg[0x302], cfg[0x303], cfg[0x304], cfg[0x305], cfg[0x306], cfg[0x307],
           *(const uint64_t *)(cfg + 0x358) ? "set" : "zero");
    // The rest initializeJITPageReservation touches (24B156): +0x10/+0x18 and +0x318/+0x320 (the executable memory's bounds,
    // stored once the reservation is in place), +0x38c and +0x390 (its size and a hint), +0xa09 and +0xa39 (flags it tests).
    // Addresses are printed as set or zero only.
    printf("s9jit: %s: +0x10 %s +0x18 %s +0x318 %s +0x320 %s, +0x38c %#x, +0x390 %s, +0xa09 %02x +0xa39 %02x\n", when,
           *(const uint64_t *)(cfg + 0x10) ? "set" : "zero", *(const uint64_t *)(cfg + 0x18) ? "set" : "zero",
           *(const uint64_t *)(cfg + 0x318) ? "set" : "zero", *(const uint64_t *)(cfg + 0x320) ? "set" : "zero",
           *(const uint32_t *)(cfg + 0x38c), *(const uint64_t *)(cfg + 0x390) ? "set" : "zero", cfg[0xa09], cfg[0xa39]);
}

// mach_vm.h isn't in the iOS SDK; libsystem_kernel exports it.
extern kern_return_t mach_vm_remap(vm_map_t, mach_vm_address_t *, mach_vm_size_t, mach_vm_offset_t, int, vm_map_t,
                                   mach_vm_address_t, boolean_t, vm_prot_t *, vm_prot_t *, vm_inherit_t);

// JSC's reservation, step by step as 24B156's initializeJITPageReservation does it (+0x38c 0, +0xa09 0, 16 KiB pages): mmap
// of 512 MiB + 2 pages (prot 7, MAP_JIT | MAP_ANON | MAP_PRIVATE, tag 64), then an RW alias of all but the first page
// (mach_vm_remap, flags 9, inheritance 1), then vm_protect max: the first page execute-only, the rest RX, the alias RW. JSC
// keeps the result of none of these in g_config if the mmap fails, so m4-ios27-g4d couldn't tell which step stops it.
static void replayReservation(void)
{
    const size_t page = 0x4000, size = 0x20000000;
    void *p = mmap(NULL, size + 2 * page, 7, MAP_JIT | MAP_ANON | MAP_PRIVATE, VM_MAKE_TAG(64), 0);
    if (p == MAP_FAILED) {
        printf("s9jit: replay: mmap 512 MiB MAP_JIT rwx tag 64: errno %d\n", errno);
        return;
    }
    printf("s9jit: replay: mmap ok\n");
    mach_vm_address_t base = (mach_vm_address_t)p, rx = base + page, rw = 0;
    const mach_vm_size_t len = size - page;
    vm_prot_t cur = 0, max = 0;
    kern_return_t kr = mach_vm_remap(mach_task_self(), &rw, len, 0, 9, mach_task_self(), rx, 0, &cur, &max, 1);
    printf("s9jit: replay: mach_vm_remap %d (cur %d max %d)\n", kr, cur, max);
    if (kr == KERN_SUCCESS) {
        printf("s9jit: replay: vm_protect thunk page max x: %d\n", vm_protect(mach_task_self(), base, page, 1, VM_PROT_EXECUTE));
        printf("s9jit: replay: vm_protect region max rx: %d\n", vm_protect(mach_task_self(), rx, len, 1, 5));
        printf("s9jit: replay: vm_protect alias max rw: %d\n", vm_protect(mach_task_self(), rw, len, 1, 3));
        vm_deallocate(mach_task_self(), rw, len);
    }
    munmap(p, size + 2 * page);
}

static double ms(uint64_t t0, uint64_t t1)
{
    static mach_timebase_info_data_t tb;
    if (!tb.denom)
        mach_timebase_info(&tb);
    return (double)(t1 - t0) * tb.numer / tb.denom / 1e6;
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        int rounds = argc > 1 ? atoi(argv[1]) : 12;
        struct sigaction sa = {0};
        sa.sa_sigaction = fault;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGILL, &sa, NULL);
        sigaction(SIGSEGV, &sa, NULL);
        sigaction(SIGBUS, &sa, NULL);
        setvbuf(stdout, NULL, _IOLBF, 0);

        uint64_t t0 = traps();
        printf("s9jit: kern.s9_pac.traps at start %llu\n", t0);
        diagnose("start");
        JSContext *ctx = [JSContext new];
        __block NSString *error = nil;
        ctx.exceptionHandler = ^(JSContext *c, JSValue *e) { (void)c; error = [e toString]; };
        // An integer loop, a property-heavy loop and a call-heavy one, each checked against the same sums in C.
        [ctx evaluateScript:@"function sq(n){let s=0;for(let i=0;i<n;i++){s=(s+Math.imul(i,i))|0;}return s;}"
                             "function obj(n){let o={a:1,b:2};let s=0;for(let i=0;i<n;i++){o.a=(o.a+i)|0;o.b^=o.a;s=(s+o.b)|0;}return s;}"
                             "function add(a,b){return (a+b)|0;}"
                             "function calls(n){let s=0;for(let i=0;i<n;i++){s=add(s,i);}return s;}"];
        if (error) {
            printf("s9jit: script error %s\n", error.UTF8String);
            return 2;
        }
        diagnose("after JSContext");
        jitRegions("before");
        int bad = 0;
        const int n = 2000000;
        for (int r = 0; r < rounds; r++) {
            int32_t want_sq = 0, want_obj = 0, want_calls = 0, a = 1, b = 2;
            for (int i = 0; i < n; i++) {
                want_sq = (int32_t)((uint32_t)want_sq + (uint32_t)i * (uint32_t)i);
                a = (int32_t)((uint32_t)a + (uint32_t)i);
                b ^= a;
                want_obj = (int32_t)((uint32_t)want_obj + (uint32_t)b);
                want_calls = (int32_t)((uint32_t)want_calls + (uint32_t)i);
            }
            uint64_t before = traps(), s = mach_absolute_time();
            int32_t got_sq = [[ctx[@"sq"] callWithArguments:@[@(n)]] toInt32];
            int32_t got_obj = [[ctx[@"obj"] callWithArguments:@[@(n)]] toInt32];
            int32_t got_calls = [[ctx[@"calls"] callWithArguments:@[@(n)]] toInt32];
            uint64_t e = mach_absolute_time(), after = traps();
            int ok = got_sq == want_sq && got_obj == want_obj && got_calls == want_calls && !error;
            bad += !ok;
            printf("s9jit: round %d: %.1f ms, traps +%llu, %s\n", r, ms(s, e), after - before,
                   ok ? "results match" : "RESULTS DIFFER");
            if (!ok)
                printf("s9jit:   sq %d/%d obj %d/%d calls %d/%d%s%s\n", got_sq, want_sq, got_obj, want_obj, got_calls, want_calls,
                       error ? " error " : "", error ? error.UTF8String : "");
        }
        jitRegions("after");
        diagnose("end");
        replayReservation();
        uint64_t t1 = traps();
        printf("s9jit: kern.s9_pac.traps at end %llu (+%llu); %d of %d rounds wrong\n", t1, t1 - t0, bad, rounds);
        return bad ? 1 : 0;
    }
}
