// Tries, from an ordinary process on the phone, what NativeAdreno-zzzzz-hardening.patch is meant to refuse, and checks that
// the ordinary calls still work. Build and run: build.sh beside this file. Run it only against a kernel with that patch: on an
// older one the ring test writes into the live command ring.
#include <mach/mach.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// IOKit's user API; the iOS SDK ships the library without its headers.
typedef mach_port_t io_connect_t, io_service_t;
extern const mach_port_t kIOMainPortDefault;
void *IOServiceMatching(const char *);
io_service_t IOServiceGetMatchingService(mach_port_t, void *);
kern_return_t IOServiceOpen(io_service_t, task_port_t, uint32_t, io_connect_t *);
kern_return_t IOServiceClose(io_connect_t);
kern_return_t IOConnectCallStructMethod(mach_port_t, uint32_t, const void *, size_t, void *, size_t *);
kern_return_t IOConnectMapMemory64(io_connect_t, uint32_t, task_port_t, mach_vm_address_t *, mach_vm_size_t *, uint32_t);
kern_return_t IOConnectUnmapMemory64(io_connect_t, uint32_t, task_port_t, mach_vm_address_t);

enum { Query = 1, BoAlloc, BoMap, BoFree, Submit, WaitFence, GetTimestamp, GetStatus, SetMetadata, GetMetadata,
       CreateQueue, CloseQueue, BoCpuMap, BoCpuUnmap, GetDeviceInfo };
// IOKit reports any mapping clientMemoryForType refuses as kIOReturnBadArgument.
enum { NotPermitted = 0xe00002e2, Unsupported = 0xe00002c7, MapRefused = 0xe00002c2 };
enum { RingIova = 0x200000, RingBytes = 0x8000 };

struct alloc { uint64_t bytes; uint32_t align_log2, contiguous; };
struct map { uint64_t handle, iova; uint32_t permissions, writeback, shareability, reserved; };
struct cpumap { uint32_t token, reserved; uint64_t bytes; };
struct cpuunmap { uint64_t handle; uint32_t token, reserved; };
struct submit { uint32_t count, reserved; uint64_t queue, wait_fence, wait_ns; struct { uint64_t handle, iova, bytes; } b[128]; };
struct wait { uint64_t fence, timeout_ns; };
struct status { uint64_t faults, suspends; };
struct info { uint32_t chip, gmem; uint64_t gmem_base, trap, va_start, va_size; uint32_t rest[6]; };

static int failures;
static void check(const char *what, int ok, unsigned got) {
    printf("%-52s %s (%#x)\n", what, ok ? "ok" : "FAIL", got);
    fflush(stdout);
    if (!ok) failures++;
}
static kern_return_t call(io_connect_t c, uint32_t method, const void *in, size_t n, void *out, size_t m) {
    size_t got = m;
    return IOConnectCallStructMethod(c, method, in, n, out, m ? &got : NULL);
}

// A CP type-7 packet header (a6xx_pm4): the opcode and the count, each with its odd parity bit.
static uint32_t parity(uint32_t v) { return (0x9669 >> (0xf & (v ^ v >> 4 ^ v >> 8 ^ v >> 12 ^ v >> 16 ^ v >> 20 ^ v >> 24 ^ v >> 28))) & 1; }
static uint32_t pkt7(uint32_t op, uint32_t n) { return 0x70000000 | n | parity(n) << 15 | (op & 0x7f) << 16 | parity(op) << 23; }

struct bo { uint64_t handle, iova; uint32_t token; volatile uint32_t *cpu; mach_vm_address_t address; };
static int makeBo(io_connect_t c, struct bo *b, uint64_t iova) {
    struct alloc a = {0x4000, 14, 0};
    struct map m = {0, iova, 3, 0, 2, 0};
    struct cpumap r = {0};
    mach_vm_size_t size = 0;
    uint64_t out = 0;
    kern_return_t k = call(c, BoAlloc, &a, sizeof a, &b->handle, 8);
    if (!k) { m.handle = b->handle; k = call(c, BoMap, &m, sizeof m, &out, 8); }
    if (!k) k = call(c, BoCpuMap, &b->handle, 8, &r, sizeof r);
    if (!k) { b->token = r.token; k = IOConnectMapMemory64(c, r.token, mach_task_self(), &b->address, &size, 1); }
    if (k) return k;
    b->iova = iova;
    b->cpu = (volatile uint32_t *)b->address;
    return 0;
}

int main(void) {
    io_service_t service = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOAcceleratorES"));
    io_connect_t c = 0, other = 0;
    kern_return_t k = IOServiceOpen(service, mach_task_self(), 0x4147, &c);
    check("an app can still open the GPU", !k && c, k);
    if (k) return 1;

    // the display hand-off
    k = IOServiceOpen(service, mach_task_self(), 0x4148, &other);
    check("hand-off connection refused", k == NotPermitted, k);
    if (!k) IOServiceClose(other);
    uint32_t tunnel[2] = {0x4e544e4c, 0x7000};
    uint8_t mode[40];
    k = call(c, 1, tunnel, sizeof tunnel, mode, sizeof mode);
    check("display hand-off call refused", k == NotPermitted, k);
    mach_vm_address_t at = 0;
    mach_vm_size_t size = 0;
    k = IOConnectMapMemory64(c, 0x5343, mach_task_self(), &at, &size, 1);
    check("scanout mapping refused", (unsigned)k == MapRefused, k);

    // buffers
    struct alloc contiguous = {0x4000, 14, 1};
    uint64_t handle = 0;
    k = call(c, BoAlloc, &contiguous, sizeof contiguous, &handle, 8);
    check("contiguous buffer refused", k == Unsupported, k);
    struct info info = {0};
    k = call(c, GetDeviceInfo, NULL, 0, &info, sizeof info);
    check("device info", !k && info.va_start, k);
    struct bo cmd = {0}, result = {0};
    k = makeBo(c, &cmd, info.va_start);
    check("command buffer: alloc, map, CPU view", !k, k);
    if (k) return 1;
    k = makeBo(c, &result, info.va_start + 0x10000);
    check("result buffer: alloc, map, CPU view", !k, k);
    if (k) return 1;

    // a freed buffer's view cannot be asked for again
    struct bo gone = {0};
    k = makeBo(c, &gone, info.va_start + 0x20000);
    check("third buffer", !k, k);
    gone.cpu[0] = 0x12345678;
    check("its memory reads back", gone.cpu[0] == 0x12345678, gone.cpu[0]);
    struct cpuunmap u = {gone.handle, gone.token, 0};
    k = call(c, BoCpuUnmap, &u, sizeof u, NULL, 0);
    check("CPU view given back", !k, k);
    k = call(c, BoFree, &gone.handle, 8, NULL, 0);
    check("buffer freed", !k, k);
    at = 0; size = 0;
    k = IOConnectMapMemory64(c, gone.token, mach_task_self(), &at, &size, 1);
    check("no view of the freed buffer", (unsigned)k == MapRefused, k);
    at = 0; size = 0;
    k = IOConnectMapMemory64(c, 0x7fffffff, mach_task_self(), &at, &size, 1);
    check("huge view number refused", (unsigned)k == MapRefused, k);

    // The command ring, last dword. First a plain write, to show the GPU runs our commands; then the ring: read it, write a
    // CP_NOP header there, read it again. Read only means the write faults and the word stays.
    const uint64_t ring = RingIova + RingBytes - 4, r = result.iova;
    static struct submit s;
    struct status before = {0}, after = {0};
    uint64_t fence = 0;
    for (int stage = 0; stage < 2; stage++) {
        volatile uint32_t *w = cmd.cpu;
        unsigned n = 0;
        if (stage == 0) {
            w[n++] = pkt7(0x3d, 3); w[n++] = (uint32_t)r; w[n++] = (uint32_t)(r >> 32); w[n++] = 0x600dc0de;   // CP_MEM_WRITE
            w[n++] = pkt7(0x73, 5); w[n++] = 0;                                                              // CP_MEM_TO_MEM
            w[n++] = (uint32_t)(r + 4); w[n++] = (uint32_t)((r + 4) >> 32);
            w[n++] = (uint32_t)ring; w[n++] = (uint32_t)(ring >> 32);
        } else {
            w[n++] = pkt7(0x3d, 3); w[n++] = (uint32_t)ring; w[n++] = (uint32_t)(ring >> 32); w[n++] = pkt7(0x10, 0);
        }
        w[n++] = pkt7(0x12, 0);   // CP_WAIT_MEM_WRITES
        __asm__ volatile("dsb sy" ::: "memory");
        k = call(c, GetStatus, NULL, 0, &before, sizeof before);
        s.count = 1; s.b[0].handle = cmd.handle; s.b[0].iova = cmd.iova; s.b[0].bytes = n * 4;
        k = call(c, Submit, &s, sizeof s, &fence, 8);
        check(stage == 0 ? "submit: plain write and ring read" : "submit: ring write", !k, k);
        struct wait q = {fence, 3000000000ull};
        k = call(c, WaitFence, &q, sizeof q, NULL, 0);
        sleep(1);
        const kern_return_t waited = k;
        k = call(c, GetStatus, NULL, 0, &after, sizeof after);
        if (stage == 0) {
            check("fence reached", !waited, waited);
            check("the GPU's write arrived", result.cpu[0] == 0x600dc0de, result.cpu[0]);
            check("no fault so far", !k && after.faults == before.faults, (unsigned)(after.faults - before.faults));
            printf("ring's last word: %#x\n", result.cpu[1]);
        } else {
            // The status count lags the driver's recovery, so the proof is in the kernel log: "last FSR 0x8 FAR lo 0x207ff0" (a
            // permission fault at the ring), then one GPU restart.
            printf("ring write: wait %#x, faults %llu -> %llu; now look for FSR 0x8 at the ring in the kernel log\n", waited,
                   before.faults, after.faults);
        }
    }
    IOServiceClose(c);
    printf("%d failed\n", failures);
    return failures != 0;
}
