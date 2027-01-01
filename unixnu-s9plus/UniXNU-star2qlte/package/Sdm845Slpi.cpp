// SPDX-License-Identifier: BSD-2-Clause-Patent
// The sensor co-processor (SLPI) of the S9+ (s9slpi=; off by default). Stage 1 (s9slpi=1) reads what XNU needs to start it; stage 2
// (s9slpi=2) starts it.
// The ambient light sensor (ams TMD4906, also proximity) is reachable only through the SLPI; Lineage's device tree has no AP-side
// node for it. unixnu-s9plus/HANDOFF-ios27-usable.md, "Light sensor".
//
// Lineage's downstream description (qcom,ssc@5c00000, qcom,pil-tz-generic): PAS peripheral 12, firmware slpi.mdt (the apnhlos FAT
// partition), memory pil_slpi_region 0x96700000 + 16 MiB, SMEM item 424, signals AOP over QMP; GLINK "dsps" over SMEM at
// 0x86000000 (2 MiB), IPC register 0x1799000c bit 24, interrupt SPI 170. Mainline: qcom_q6v5_pas.c sdm845_slpi_resource.
//
// This stage changes nothing: TrustZone's INFO IS_CALL_AVAIL for the PAS calls and PAS IS_SUPPORTED(12) (both queries), SMEM's
// version and partition table and the items of the APPS<->DSPS partition, and AOP's QMP mailbox header. Logged as "s9slpi:" lines.
//
// Stage 2, as mainline's qcom_q6v5_pas adsp_start for sdm845_slpi_resource, from a kernel thread once /dev/disk0s16 (apnhlos, FAT)
// opens: image/slpi.mdt (the ELF header and program headers, then the hash segment: the PAS metadata as it is) to 0x8c40c000 (in
// UEFI's "IPA and GPU" reserve, past the zap shader's metadata; TrustZone takes 32-bit addresses), AOP told
// "{class: image, res: load_state, name: slpi, val: on}" over QMP, PAS init-image(12), mem-setup(12, 0x96700000, 16 MiB) (UEFI's
// "SLPI" reserve; the image is relocatable and spans exactly 16 MiB), each loadable segment from image/slpi.bNN to its place
// (zero-filled to p_memsz), auth-and-reset(12); then the APPS<->DSPS SMEM partition watched for 20 s (the SLPI's SMP2P item 481 and
// GLINK's appear there). Stage 4 (s9slpi=4) adds FastRPC, which the SLPI's sensor framework needs before it registers any sensor:
// see "Stage 4" below. Stage 3 (s9slpi=3) then talks to it: GLINK over SMEM (qcom_glink_smem/qcom_glink_native: our FIFO, item 479,
// allocated under TCSR mutex 3; kicks through APCS IPC bit 24; the SLPI's FIFO polled every 10 ms), the IPCRTR channel, QRTR (we are
// node 1), and QMI to the SEE client service (400): the SUID lookup for "ambient_light", then its on-change config; each lux sample
// goes to s9_slpi_lux_milli. Message formats as in Linux and libssc (sns_client.proto, sns_suid.proto, sns_std_sensor.proto). No
// power-domain votes (lcx, lmx) yet: CX and MX are up while the system runs.
// The SMC helpers follow Linux's qcom_scm-smc.c as Trogdor-ipadOS's coachz-prelink-wifi.patch does (BSD-2-Clause, chiba233).
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <pexpert/pexpert.h>
#include <kern/thread.h>
#include <kern/clock.h>
#include <kern/task.h>
#include <sys/fcntl.h>
#include <sys/vnode.h>
#include <sys/sysctl.h>
#include <sys/proc.h>
#include <sys/errno.h>
#include <libkern/OSKextLib.h>
#include <mach/kmod.h>
#include "S9Dark.h"

extern "C" {
uint32_t s9_slpi_lux_milli;    // the last ambient light sample, in thousandths of a lux (stage 3)
uint32_t s9_slpi_lux_events;
void native_sensor_report(unsigned kind, const int32_t *milli);   // HidInputProbe.cpp
void native_sensor_interval(unsigned kind, uint32_t us);   // from iOS, through NativeHidInput
uint64_t s9_slpi_lux_ns;       // uptime of the last sample
extern const uint8_t s9_slpi_files[], s9_slpi_files_end[];   // the sensor registry and configs, packed at build time (stage 4)
// The speakers (Sdm845Audio.cpp), for the tone (s9adsp=4)
int s9_amp_prepare(void);
void s9_amp_power(int on);
void s9_amp_report(const char *when);
uint64_t s9_audio_dma(uint32_t *bytes);
void s9_audio_dma_report(const char *when);
int16_t *s9_audio_buffer(uint32_t *size);
void s9_amp_volume(unsigned level);
void s9_codec_power(void);
}

namespace {
extern unsigned gAdspLevel;   // the ADSP stage (s9adsp=), below
constexpr uint64_t kSmemBase = 0x86000000, kSmemSize = 0x200000, kAopQmp = 0x0c300000;
constexpr uint32_t kHostApps = 0, kHostDsps = 3;   // SMEM hosts; the SLPI is PAS peripheral 12

struct Window {IOMemoryMap *map; uintptr_t va;};
bool mapWindow(Window &w, uint64_t base, uint64_t size) {
    IODeviceMemory *range = IODeviceMemory::withRange(base, size);
    w.map = range ? range->map(kIOMapInhibitCache) : nullptr;
    if (range) range->release();
    w.va = w.map ? w.map->getVirtualAddress() : 0;
    return w.va != 0;
}
void unmapWindow(Window &w) {if (w.map) w.map->release(); w.map = nullptr; w.va = 0;}
// Uncached shared memory: aligned word loads only.
uint32_t word(const Window &w, uint32_t offset) {return *reinterpret_cast<volatile uint32_t *>(w.va + (offset & ~3u));}
uint16_t half(const Window &w, uint32_t offset) {return (uint16_t)(word(w, offset) >> (8 * (offset & 2)));}

// SMC64 SIP fast call: x0 function, x1 arginfo, x2 the argument. Returns x0 (status); *result = x1.
uint64_t smcFast(uint64_t function, uint64_t arguments, uint64_t argument, uint64_t *result) {
    register uint64_t x0 __asm__("x0") = function;
    register uint64_t x1 __asm__("x1") = arguments;
    register uint64_t x2 __asm__("x2") = argument;
    register uint64_t x3 __asm__("x3") = 0, x4 __asm__("x4") = 0, x5 __asm__("x5") = 0, x6 __asm__("x6") = 0;
    __asm__ volatile("smc #0" : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3), "+r"(x4), "+r"(x5), "+r"(x6) :
                     : "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "memory");
    *result = x1;
    return x0;
}
// SMC64 SIP standard (yielding) call, as __scm_smc_do_quirk: resumed with x0 = 1 and the session in x6 while TrustZone answers
// INTERRUPTED (1), tried again after 30 ms on V2_EBUSY (-12), at most 20 times.
uint64_t smcStd(uint64_t function, uint64_t arguments, uint64_t a2, uint64_t *result, uint64_t *more = nullptr, uint64_t a3 = 0,
              uint64_t a4 = 0, uint64_t a5 = 0) {
    uint64_t r0 = 0, r1 = 0, r2 = 0, r3 = 0;
    for (unsigned busy = 0; busy < 20; busy++) {
        uint64_t first = function, session = 0;
        unsigned rounds = 0;
        do {
            register uint64_t x0 __asm__("x0") = first;
            register uint64_t x1 __asm__("x1") = arguments;
            register uint64_t x2 __asm__("x2") = a2;
            register uint64_t x3 __asm__("x3") = a3, x4 __asm__("x4") = a4, x5 __asm__("x5") = a5;
            register uint64_t x6 __asm__("x6") = session;
            __asm__ volatile("smc #0" : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3), "+r"(x4), "+r"(x5), "+r"(x6) :
                             : "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "memory");
            r0 = x0; r1 = x1; r2 = x2; r3 = x3; session = x6; first = 1;
        } while (r0 == 1 && ++rounds < 100000);
        if (r0 != (uint64_t)-12) break;
        IODelay(30000);
    }
    *result = r1;
    if (more) {more[0] = r2; more[1] = r3;}
    return r0;
}
// SCM_SMC_FNID(svc, cmd) in the SIP range; fast and standard forms.
constexpr uint64_t fnid(uint32_t svc, uint32_t cmd) {return (2ull << 24) | ((svc & 0xff) << 8) | (cmd & 0xff);}
constexpr uint64_t fast(uint32_t svc, uint32_t cmd) {return 0xc0000000ull | fnid(svc, cmd);}   // fast | SMC64
constexpr uint64_t standard(uint32_t svc, uint32_t cmd) {return 0x40000000ull | fnid(svc, cmd);}

void scmProbe() {
    static const struct {uint32_t svc, cmd; const char *name;} calls[] = {
        {0x02, 0x01, "pas init-image"}, {0x02, 0x02, "pas mem-setup"}, {0x02, 0x05, "pas auth-and-reset"},
        {0x02, 0x06, "pas shutdown"}, {0x02, 0x07, "pas is-supported"}, {0x0c, 0x16, "mp assign-mem"},
    };
    for (const auto &c : calls) {
        uint64_t available = 0;
        const uint64_t status = smcFast(fast(0x06, 0x01), 1, fnid(c.svc, c.cmd), &available);
        IOLog("s9slpi: scm %s (%#x/%#x): status %#llx available %llu\n", c.name, c.svc, c.cmd, status, available);
    }
    // slpi1: IS_SUPPORTED(12) answered 0. Mainline loads ADSP (1), CDSP (18), SLPI (12) and the GPU zap shader (13) through PAS on
    // SDM845, so their answers tell a refusal from a misread reply; x2 and x3 are logged too.
    static const uint32_t ids[] = {1, 4, 6, 9, 12, 13, 18};
    for (uint32_t id : ids) {
        uint64_t supported = 0, more[2] = {};
        const uint64_t status = smcStd(standard(0x02, 0x07), 1, id, &supported, more);
        IOLog("s9slpi: scm pas is-supported(%u): status %#llx x1 %#llx x2 %#llx x3 %#llx\n", id, status, supported, more[0], more[1]);
    }
}

constexpr uint64_t kLmhPage = 0xaa1e0000;   // S9Log's UFS_DMA reserve, unused there: TrustZone takes 32-bit addresses
// Mainline smem.c: the partition table in the last 4 KiB ("$TOC", version, entries, 48-byte entries), partition headers ("$PRT",
// hosts, size, free offsets; 32 bytes), uncached private entries (canary 0xa5a5, item, size, padding; 16 bytes).
void smemProbe() {
    Window smem{};
    if (!mapWindow(smem, kSmemBase, kSmemSize)) {IOLog("s9slpi: smem map failed\n"); return;}
    IOLog("s9slpi: smem version[7] %#x initialized %#x\n", word(smem, 64 + 7 * 4), word(smem, 192));
    const uint32_t table = kSmemSize - 0x1000;
    const uint32_t magic = word(smem, table), version = word(smem, table + 4), entries = word(smem, table + 8);
    IOLog("s9slpi: smem ptable magic %#x version %u entries %u\n", magic, version, entries);
    if (magic != 0x434f5424 || entries > 64) {unmapWindow(smem); return;}
    for (uint32_t i = 0; i < entries; i++) {
        const uint32_t e = table + 32 + 48 * i;
        const uint32_t offset = word(smem, e), size = word(smem, e + 4), flags = word(smem, e + 8), hosts = word(smem, e + 12);
        const uint32_t host0 = hosts & 0xffff, host1 = hosts >> 16;
        IOLog("s9slpi: smem partition %u: hosts %u/%u offset %#x size %#x flags %#x cacheline %u\n", i, host0, host1, offset, size,
              flags, word(smem, e + 16));
        const bool slpi = (host0 == kHostApps && host1 == kHostDsps) || (host0 == kHostDsps && host1 == kHostApps);
        if (!slpi || !size || offset >= kSmemSize || size > kSmemSize - offset) continue;
        const uint32_t prt = word(smem, offset), free = word(smem, offset + 12);
        IOLog("s9slpi: dsps partition magic %#x hosts %#x size %#x free uncached %#x cached %#x\n", prt, word(smem, offset + 4),
              word(smem, offset + 8), free, word(smem, offset + 16));
        if (prt != 0x54525024 || free > size) continue;
        for (uint32_t at = 32, n = 0; at + 16 <= free && n < 64; n++) {
            const uint32_t canary = half(smem, offset + at), item = half(smem, offset + at + 2), bytes = word(smem, offset + at + 4);
            const uint32_t padHdr = half(smem, offset + at + 10);
            if (canary != 0xa5a5) {IOLog("s9slpi: dsps item at %#x: canary %#x, stop\n", at, canary); break;}
            IOLog("s9slpi: dsps item %u: %#x bytes\n", item, bytes);
            at += 16 + padHdr + bytes;
        }
    }
    unmapWindow(smem);
}

// AOP's QMP mailbox (aoss_qmp): magic 'MAIL', version, features, then the link and channel states.
void qmpProbe() {
    Window qmp{};
    if (!mapWindow(qmp, kAopQmp, 0x1000)) {IOLog("s9slpi: qmp map failed\n"); return;}
    IOLog("s9slpi: qmp magic %#x version %u features %#x ucore link %#x/%#x ch %#x/%#x mbox size %u at %#x\n", word(qmp, 0),
          word(qmp, 4), word(qmp, 8), word(qmp, 12), word(qmp, 16), word(qmp, 20), word(qmp, 24), word(qmp, 28), word(qmp, 32));
    unmapWindow(qmp);
}
// ---- Stage 2 ----

constexpr uint64_t kSlpiMeta = 0x8c40c000, kSlpiMetaMax = 0x8000, kSlpiMem = 0x96700000, kSlpiMemSize = 0x1000000, kApcsIpc = 0x1799000c;
constexpr uint32_t kSlpiPas = 12;

void sleepMs(unsigned ms) {IOSleep(ms);}
uint32_t le32(const uint8_t *p) {return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;}
uint16_t le16(const uint8_t *p) {return uint16_t(p[0] | p[1] << 8);}

// The raw partition, read in whole 4 KiB device blocks through a bounce buffer.
struct Disk {
    vnode_t vp = nullptr;
    vfs_context_t ctx = nullptr;
    uint8_t *bounce = nullptr;
    static constexpr size_t kBounce = 256 * 1024;
    int read(uint64_t offset, void *out, size_t bytes) {
        uint8_t *dst = static_cast<uint8_t *>(out);
        while (bytes) {
            const uint64_t block = offset & ~0xfffull, skip = offset - block;
            size_t span = (size_t)((skip + bytes + 0xfff) & ~0xfffull);
            if (span > kBounce) span = kBounce;
            int resid = 0;
            const int error = vn_rdwr(UIO_READ, vp, (caddr_t)bounce, (int)span, (off_t)block, UIO_SYSSPACE, IO_NOAUTH,
                                      vfs_context_ucred(ctx), &resid, vfs_context_proc(ctx));
            if (error || resid) return error ? error : EIO;
            size_t n = span - (size_t)skip;
            if (n > bytes) n = bytes;
            memcpy(dst, bounce + skip, n);
            dst += n; offset += n; bytes -= n;
        }
        return 0;
    }
};

// FAT12/16/32 (Microsoft's FAT specification): the BPB, the FAT, 8.3 directory entries, cluster chains.
struct Fat {
    Disk *disk;
    const char *tag = "s9slpi";
    uint32_t sector = 0, cluster = 0, fatStart = 0, rootStart = 0, rootBytes = 0, dataStart = 0, rootCluster = 0, clusters = 0;
    unsigned bits = 0;
    bool open(Disk *d) {
        disk = d;
        uint8_t b[512];
        if (disk->read(0, b, sizeof b) || b[510] != 0x55 || b[511] != 0xaa) return false;
        sector = le16(b + 11);
        const uint32_t perCluster = b[13], reserved = le16(b + 14), fats = b[16], rootEntries = le16(b + 17);
        const uint32_t total = le16(b + 19) ? le16(b + 19) : le32(b + 32), fatSectors = le16(b + 22) ? le16(b + 22) : le32(b + 36);
        if (!sector || (sector & (sector - 1)) || !perCluster || !fats || !fatSectors) return false;
        cluster = sector * perCluster;
        const uint32_t rootSectors = (rootEntries * 32 + sector - 1) / sector;
        fatStart = reserved * sector;
        rootStart = (reserved + fats * fatSectors) * sector;
        rootBytes = rootSectors * sector;
        dataStart = rootStart + rootBytes;
        clusters = (total - (reserved + fats * fatSectors + rootSectors)) / perCluster;
        bits = clusters < 4085 ? 12 : clusters < 65525 ? 16 : 32;
        rootCluster = bits == 32 ? le32(b + 44) : 0;
        IOLog("%s: fat%u, %u-byte sectors, %u-byte clusters, %u clusters\n", tag, bits, sector, cluster, clusters);
        return bits != 12;
    }
    uint32_t next(uint32_t c) {
        uint8_t e[4] = {};
        if (disk->read(fatStart + (uint64_t)c * (bits / 8), e, bits / 8)) return 0;
        const uint32_t v = bits == 16 ? le16(e) : le32(e) & 0x0fffffff;
        return v >= (bits == 16 ? 0xfff8u : 0x0ffffff8u) || v < 2 ? 0 : v;
    }
    uint64_t at(uint32_t c) {return dataStart + (uint64_t)(c - 2) * cluster;}
    // Reads up to bytes of the chain from c (0: FAT16's fixed root directory) into out; returns the bytes read.
    size_t readChain(uint32_t c, uint8_t *out, size_t bytes) {
        if (!c) {size_t n = bytes < rootBytes ? bytes : rootBytes; return disk->read(rootStart, out, n) ? 0 : n;}
        size_t done = 0;
        for (unsigned guard = 0; c && done < bytes && guard < 1u << 20; c = next(c), guard++) {
            size_t n = bytes - done < cluster ? bytes - done : cluster;
            if (disk->read(at(c), out + done, n)) return 0;
            done += n;
        }
        return done;
    }
    // The entry named name83 (11 bytes, space-padded, upper case) in the directory at c: its first cluster and size.
    bool find(uint32_t c, const char *name83, uint32_t *first, uint32_t *size, bool *directory) {
        const size_t cap = 256 * 1024;
        uint8_t *dir = static_cast<uint8_t *>(IOMallocData(cap));
        if (!dir) return false;
        const size_t n = readChain(c ? c : rootCluster, dir, cap);
        bool found = false;
        for (size_t at = 0; at + 32 <= n; at += 32) {
            const uint8_t *e = dir + at;
            if (!e[0]) break;
            if (e[0] == 0xe5 || e[11] == 0x0f || (e[11] & 0x08)) continue;
            if (memcmp(e, name83, 11)) continue;
            *first = (bits == 32 ? (uint32_t)le16(e + 20) << 16 : 0) | le16(e + 26);
            *size = le32(e + 28);
            *directory = (e[11] & 0x10) != 0;
            found = true;
            break;
        }
        IOFreeData(dir, cap);
        return found;
    }
};

// aoss_qmp: our link and channel up (acknowledging AOP's), then one message through our mailbox (length last, AOP clears it).
bool qmpWait(volatile uint32_t *w, uint32_t want, unsigned ms) {
    for (unsigned i = 0; i <= ms; i++) {if (*w == want) return true; IODelay(1000);}
    return false;
}
int qmpLoadState(const char *text) {
    Window q{}, ipc{};
    if (!mapWindow(q, kAopQmp, 0x1000) || !mapWindow(ipc, kApcsIpc & ~0xfffull, 0x1000)) {unmapWindow(q); return -1;}
    volatile uint32_t *d = reinterpret_cast<volatile uint32_t *>(q.va);
    volatile uint32_t *kick = reinterpret_cast<volatile uint32_t *>(ipc.va + (kApcsIpc & 0xfff));
    int result = -2;
    if (d[0] == 0x4d41494c && d[1] == 1) {
        const uint32_t up = 0xffff;
        d[0x10 / 4] = d[0x0c / 4];
        d[0x24 / 4] = up; __asm__ volatile("dsb sy" ::: "memory"); *kick = 1;
        const bool link = qmpWait(&d[0x28 / 4], up, 1000);
        d[0x2c / 4] = up; __asm__ volatile("dsb sy" ::: "memory"); *kick = 1;
        const bool channel = link && qmpWait(&d[0x14 / 4], up, 1000);
        d[0x18 / 4] = up; __asm__ volatile("dsb sy" ::: "memory"); *kick = 1;
        const bool acked = channel && qmpWait(&d[0x30 / 4], up, 1000);
        IOLog("s9slpi: qmp open: link %d channel %d acked %d\n", link, channel, acked);
        if (acked) {
            uint32_t words[16] = {};
            const size_t length = strlen(text);
            memcpy(words, text, length < 63 ? length : 63);
            volatile uint32_t *box = d + d[0x38 / 4] / 4;
            for (unsigned i = 0; i < 16; i++) box[1 + i] = words[i];
            box[0] = sizeof words;
            __asm__ volatile("dsb sy" ::: "memory");
            *kick = 1;
            if (qmpWait(&box[0], 0, 1000)) result = 0;
            else {box[0] = 0; result = -3;}
        }
    }
    unmapWindow(q); unmapWindow(ipc);
    return result;
}

// The APPS<->host partition's items (the SLPI: DSPS, 3; the ADSP: 2), logged when they change.
void watchPartition(unsigned seconds, uint32_t host = kHostDsps, const char *tag = "s9slpi") {
    Window smem{};
    if (!mapWindow(smem, kSmemBase, kSmemSize)) return;
    const uint32_t table = kSmemSize - 0x1000, entries = word(smem, table + 8);
    uint32_t offset = 0, size = 0;
    for (uint32_t i = 0; i < entries && i < 64; i++) {
        const uint32_t e = table + 32 + 48 * i, hosts = word(smem, e + 12);
        if (hosts == (host << 16 | kHostApps) || hosts == (kHostApps << 16 | host)) {offset = word(smem, e); size = word(smem, e + 4);}
    }
    uint32_t lastFree = ~0u;
    for (unsigned tick = 0; offset && tick < seconds * 4; tick++) {
        const uint32_t free = word(smem, offset + 12);
        if (free != lastFree && free <= size) {
            lastFree = free;
            IOLog("%s: t+%u ms: partition (host %u) free uncached %#x\n", tag, tick * 250, host, free);
            for (uint32_t at = 32, n = 0; at + 16 <= free && n < 64; n++) {
                if (half(smem, offset + at) != 0xa5a5) break;
                const uint32_t item = half(smem, offset + at + 2), bytes = word(smem, offset + at + 4);
                IOLog("%s:   item %u, %#x bytes, first words %#x %#x %#x %#x\n", tag, item, bytes, word(smem, offset + at + 16 + half(smem, offset + at + 10)),
                      word(smem, offset + at + 20), word(smem, offset + at + 24), word(smem, offset + at + 28));
                at += 16 + half(smem, offset + at + 10) + bytes;
            }
        }
        sleepMs(250);
    }
    unmapWindow(smem);
}

// One PAS image on a FAT firmware partition, started as mainline's qcom_q6v5_pas adsp_start does: the SLPI (apnhlos) and the
// ADSP (modem, s9adsp=). Its metadata goes to a low reserved slot (TrustZone takes 32-bit addresses), its segments to its region.
struct PasImage {
    const char *tag, *file, *name83;   // log prefix; lower-case base for the log; 8.3 base (8 characters, space-padded)
    uint32_t id;                       // PAS peripheral
    uint64_t meta, metaMax, mem, memSize;
    const char *loadState;             // to AOP over QMP before init-image
};
const PasImage kSlpiImage{"s9slpi", "slpi", "SLPI    ", kSlpiPas, kSlpiMeta, kSlpiMetaMax, kSlpiMem, kSlpiMemSize,
                          "{class: image, res: load_state, name: slpi, val: on}"};

int startPas(Fat &fat, const PasImage &p) {
    uint32_t imageDir = 0, size = 0;
    bool directory = false;
    if (!fat.find(0, "IMAGE      ", &imageDir, &size, &directory) || !directory) return -10;
    uint32_t mdtFirst = 0, mdtSize = 0;
    char mdtName[12];
    memcpy(mdtName, p.name83, 8); memcpy(mdtName + 8, "MDT", 4);
    if (!fat.find(imageDir, mdtName, &mdtFirst, &mdtSize, &directory) || directory || mdtSize < 52 || mdtSize > p.metaMax) return -11;
    uint8_t *mdt = static_cast<uint8_t *>(IOMallocData(mdtSize));
    if (!mdt) return -12;
    int result = 0;
    do {
        if (fat.readChain(mdtFirst, mdt, mdtSize) != mdtSize) {result = -13; break;}
        if (memcmp(mdt, "\x7f" "ELF", 4) || mdt[4] != 1) {result = -14; break;}
        const uint32_t phoff = le32(mdt + 28), phnum = le16(mdt + 44);
        if (le16(mdt + 42) != 32 || phnum < 2 || phnum > 64 || phoff + 32 * phnum > mdtSize) {result = -15; break;}
        auto ph = [&](unsigned i, unsigned f) {return le32(mdt + phoff + 32 * i + 4 * f);};   // type off va pa filesz memsz flags
        uint64_t lo = ~0ull, hi = 0;
        for (unsigned i = 0; i < phnum; i++) {
            if (ph(i, 0) != 1 || ((ph(i, 6) >> 24) & 7) == 2 || !ph(i, 5)) continue;
            lo = lo < ph(i, 3) ? lo : ph(i, 3);
            hi = hi > (uint64_t)ph(i, 3) + ph(i, 5) ? hi : (uint64_t)ph(i, 3) + ph(i, 5);
        }
        IOLog("%s: %s.mdt %u bytes, %u headers, load %#llx-%#llx\n", p.tag, p.file, mdtSize, phnum, lo, hi);
        if (lo >= hi || hi - lo > p.memSize) {result = -16; break;}
        {   // the metadata, uncached and unmapped again before TrustZone takes it
            Window m{};
            if (!mapWindow(m, p.meta, p.metaMax)) {result = -17; break;}
            volatile uint8_t *mb = reinterpret_cast<volatile uint8_t *>(m.va);
            for (uint32_t b = 0; b < p.metaMax; b++) mb[b] = b < mdtSize ? mdt[b] : 0;
            __asm__ volatile("dsb sy" ::: "memory");
            unmapWindow(m);
        }
        const int qmp = qmpLoadState(p.loadState);
        IOLog("%s: qmp load_state on: %d\n", p.tag, qmp);
        uint64_t r1 = 0;
        uint64_t r0 = smcStd(standard(0x02, 0x01), 2 | (2u << 6), p.id, &r1, nullptr, p.meta);
        IOLog("%s: pas init-image: %#llx %#llx\n", p.tag, r0, r1);
        if (r0 || r1) {result = -20; break;}
        r0 = smcStd(standard(0x02, 0x02), 3, p.id, &r1, nullptr, p.mem, p.memSize);
        IOLog("%s: pas mem-setup: %#llx %#llx\n", p.tag, r0, r1);
        if (r0 || r1) {result = -21; break;}
        Window region{};
        if (!mapWindow(region, p.mem, p.memSize)) {result = -22; break;}
        volatile uint8_t *dst = reinterpret_cast<volatile uint8_t *>(region.va);
        uint8_t *buffer = static_cast<uint8_t *>(IOMallocData(Disk::kBounce));
        unsigned loaded = 0;
        for (unsigned i = 0; buffer && i < phnum && !result; i++) {
            if (ph(i, 0) != 1 || ((ph(i, 6) >> 24) & 7) == 2 || !ph(i, 5)) continue;
            const uint64_t place = ph(i, 3) - lo, file = ph(i, 4), mem = ph(i, 5);
            if (file > mem || place + mem > p.memSize) {result = -23; break;}
            uint64_t done = 0;
            if (file) {
                char name[12];
                memcpy(name, p.name83, 8); name[8] = 'B';
                name[9] = (char)('0' + i / 10); name[10] = (char)('0' + i % 10); name[11] = 0;
                uint32_t first = 0, bytes = 0;
                if (!fat.find(imageDir, name, &first, &bytes, &directory) || bytes < file) {IOLog("%s: segment %u: no file\n", p.tag, i); result = -24; break;}
                // The chain, cluster by cluster, straight into the region
                uint32_t c = first;
                while (c && done < file) {
                    size_t n = file - done < fat.cluster ? (size_t)(file - done) : fat.cluster;
                    if (n > Disk::kBounce) n = Disk::kBounce;
                    if (fat.disk->read(fat.at(c), buffer, n)) {result = -25; break;}
                    for (size_t b = 0; b < n; b++) dst[place + done + b] = buffer[b];
                    done += n;
                    if (done < file) c = fat.next(c);
                }
                if (!result && done != file) result = -26;
            }
            for (uint64_t b = done; !result && b < mem; b++) dst[place + b] = 0;
            loaded++;
        }
        if (buffer) IOFreeData(buffer, Disk::kBounce);
        __asm__ volatile("dsb sy" ::: "memory");
        unmapWindow(region);
        IOLog("%s: %u segments loaded, result %d\n", p.tag, loaded, result);
        if (result) {smcStd(standard(0x02, 0x06), 1, p.id, &r1); break;}
        r0 = smcStd(standard(0x02, 0x05), 1, p.id, &r1);
        IOLog("%s: pas auth-and-reset: %#llx %#llx\n", p.tag, r0, r1);
        if (r0 || r1) {result = -27; smcStd(standard(0x02, 0x06), 1, p.id, &r1); break;}
    } while (false);
    IOFreeData(mdt, mdtSize);
    return result;
}

// ---- Stage 3 ----

constexpr uint64_t kTcsrMutexSmem = 0x01f43000, kApcsPage = 0x17990000;   // tcsr_mutex lock 3 (SMEM's); APCS IPC at +0xc
constexpr uint32_t kFifoBytes = 0x4000, kNode = 1, kCtrl = 0xfffffffe, kBcast = 0xffffffff, kSeePort = 0x4001,
                   kSeeService = 400;
enum : uint32_t {kVersion = 0, kVersionAck = 1, kOpen = 2, kClose = 3, kOpenAck = 4, kIntent = 5, kRxDone = 6, kIntentReq = 7,
                 kIntentReqAck = 8, kTxData = 9, kCloseAck = 11, kTxDataCont = 12, kReadNotif = 13, kRxDoneReuse = 14, kSignals = 15};
unsigned gLevel;

struct Chan {uint32_t lcid, rcid; bool openRemote, openAcked;};
struct Link {
    Window smem, ipc, mutex;
    volatile uint32_t *kick;
    uint32_t host, kickBit;            // the remote's SMEM host and its APCS IPC bit (the SLPI: 3, 24; the ADSP: 2, 8)
    const char *tag, *peer;            // log prefix and the remote's name
    bool adsp;                         // the ADSP's link: APR on apr_audio_svc instead of QRTR and FastRPC
    Chan apr, ssr, frpc;   // the ADSP's: APR, and (adsp6) glink_ssr and FastRPC opened as Linux does, their traffic only logged
    Chan apps2;            // tone4: the ADSP's second APR channel, apr_apps2, opened too, its packets parsed as APR
    bool aprOpenSent;
    uint32_t aprReady, aprStateAsks;
    bool aprVersionsAsked;
    uint64_t aprIn, aprOut;
    uint32_t part, partSize, desc, tx, rx, rxBytes, features;
    bool failed;
    Chan ipcrtr, rpc;   // IPCRTR (QRTR) and fastrpcglink-apps-dsp (FastRPC)
    uint32_t nextLiid;
    // The remote's receive intents. adsp7: 48 was too few: the ADSP advertises 48 on apr_audio_svc alone, and IPCRTR's then had no
    // room, so every QRTR send waited forever for an intent (and the ADSP never heard our hello).
    struct {uint32_t rcid, id, size; bool busy, valid;} remote[256];
    bool remoteFull;
    struct {uint32_t lcid, id, size, fill; uint8_t *data;} local[32];
    unsigned localCount;
    struct {uint8_t *data; uint32_t bytes, lcid, rcid;} pending[8];
    uint64_t in, out, qrtrIn, qrtrOut;
    uint32_t seeNode, seePort, slpiNode;
    bool seeKnown, lightKnown;
    uint16_t txn;
    uint64_t lightLow, lightHigh;
    unsigned luxEvents, otherEvents, logged;
    char channels[192];
    volatile uint32_t &w(uint32_t offset) {return *reinterpret_cast<volatile uint32_t *>(smem.va + offset);}
};
Link gLink;

bool findPartition(Link &l) {
    const uint32_t table = kSmemSize - 0x1000, entries = l.w(table + 8);
    for (uint32_t i = 0; i < entries && i < 64; i++) {
        const uint32_t e = table + 32 + 48 * i, hosts = l.w(e + 12);
        if (hosts == (l.host << 16 | kHostApps) || hosts == (kHostApps << 16 | l.host)) {l.part = l.w(e); l.partSize = l.w(e + 4);}
    }
    return l.part && l.w(l.part) == 0x54525024;
}
// An uncached item of the partition: the SMEM offset of its data and its size.
bool findItem(Link &l, uint32_t item, uint32_t *offset, uint32_t *size) {
    const uint32_t end = l.w(l.part + 12);
    for (uint32_t at = 32, n = 0; at + 16 <= end && n < 256; n++) {
        const uint32_t w0 = l.w(l.part + at), bytes = l.w(l.part + at + 4), w2 = l.w(l.part + at + 8);
        if ((w0 & 0xffff) != 0xa5a5) return false;
        if ((w0 >> 16) == item) {*offset = l.part + at + 16 + (w2 >> 16); *size = bytes - (w2 & 0xffff); return true;}
        at += 16 + (w2 >> 16) + bytes;
    }
    return false;
}
bool lockTake(Link &l) {
    volatile uint32_t *m = reinterpret_cast<volatile uint32_t *>(l.mutex.va);
    for (unsigned i = 0; i < 100000; i++) {*m = 1; __asm__ volatile("dsb sy" ::: "memory"); if (*m == 1) return true; IODelay(10);}
    return false;
}
void lockDrop(Link &l) {
    volatile uint32_t *m = reinterpret_cast<volatile uint32_t *>(l.mutex.va);
    if (*m == 1) *m = 0;
    __asm__ volatile("dsb sy" ::: "memory");
}
// qcom_smem_alloc_private: the header, then the end of uncached allocations moved past it.
int64_t smemAlloc(Link &l, uint32_t item, uint32_t size) {
    uint32_t offset = 0, have = 0;
    if (!lockTake(l)) return -16;
    int64_t result = -28;
    const uint32_t aligned = (size + 7) & ~7u, uncached = l.w(l.part + 12), cached = l.w(l.part + 16);
    if (findItem(l, item, &offset, &have)) result = offset;
    else if (cached <= l.partSize && uncached + 16 + aligned <= cached) {
        const uint32_t at = l.part + uncached;
        l.w(at) = 0xa5a5u | item << 16;
        l.w(at + 4) = aligned;
        l.w(at + 8) = aligned - size;
        l.w(at + 12) = 0;
        for (uint32_t i = 0; i < aligned; i += 4) l.w(at + 16 + i) = 0;
        __asm__ volatile("dsb sy" ::: "memory");
        l.w(l.part + 12) = uncached + 16 + aligned;
        __asm__ volatile("dsb sy" ::: "memory");
        result = at + 16;
    }
    lockDrop(l);
    return result;
}

// GLINK over SMEM. Our descriptor words: tx tail, tx head, rx tail, rx head.
void glKick(Link &l) {__asm__ volatile("dsb sy" ::: "memory"); *l.kick = 1u << l.kickBit;}
uint32_t rxAvail(Link &l) {
    const uint32_t head = l.w(l.desc + 12), tail = l.w(l.desc + 8);
    if (head >= l.rxBytes || tail >= l.rxBytes) return 0;
    return head >= tail ? head - tail : l.rxBytes - tail + head;
}
void rxPeek(Link &l, uint32_t offset, void *out, uint32_t count) {
    uint8_t *d = static_cast<uint8_t *>(out);
    const uint32_t start = l.w(l.desc + 8) + offset;
    __asm__ volatile("dmb oshld" ::: "memory");
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t at = (start + i) % l.rxBytes;
        d[i] = (uint8_t)(l.w(l.rx + (at & ~3u)) >> (8 * (at & 3u)));
    }
}
void rxAdvance(Link &l, uint32_t count) {
    const uint32_t tail = (l.w(l.desc + 8) + count) % l.rxBytes;
    __asm__ volatile("dmb osh" ::: "memory");
    l.w(l.desc + 8) = tail;
}
uint32_t txAvail(Link &l) {
    const uint32_t head = l.w(l.desc + 4), tail = l.w(l.desc);
    const uint32_t avail = tail <= head ? kFifoBytes - head + tail : tail - head;
    return avail < 16 ? 0 : avail - 16;
}
int glTx(Link &l, const void *header, uint32_t hlen, const void *data, uint32_t dlen) {
    const uint32_t total = (hlen + dlen + 7) & ~7u;
    if (l.failed || total > kFifoBytes / 2) return -1;
    for (unsigned waited = 0; txAvail(l) < total; waited++) {
        if (waited >= 2000) {l.failed = true; IOLog("%s: glink: our FIFO stayed full\n", l.tag); return -1;}
        IOSleep(1);
    }
    uint32_t head = l.w(l.desc + 4);
    for (uint32_t i = 0; i < total; i += 4) {
        uint8_t b[4];
        for (unsigned k = 0; k < 4; k++) {
            const uint32_t at = i + k;
            b[k] = at < hlen ? static_cast<const uint8_t *>(header)[at] : at - hlen < dlen ? static_cast<const uint8_t *>(data)[at - hlen] : 0;
        }
        l.w(l.tx + head) = le32(b);
        head = (head + 4) % kFifoBytes;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    l.w(l.desc + 4) = head;
    glKick(l);
    l.out++;
    return 0;
}
void glCmd(Link &l, uint32_t cmd, uint32_t p1, uint32_t p2) {const uint32_t m[2] = {cmd | p1 << 16, p2}; glTx(l, m, 8, nullptr, 0);}
int intentAdd(Link &l, uint32_t lcid, uint32_t size) {
    if (l.localCount >= 32 || !size || size > 65536) return -1;
    uint8_t *buffer = static_cast<uint8_t *>(IOMallocData(size));
    if (!buffer) return -1;
    auto &s = l.local[l.localCount++];
    s.lcid = lcid; s.id = ++l.nextLiid; s.size = size; s.fill = 0; s.data = buffer;
    const uint32_t m[4] = {kIntent | lcid << 16, 1, size, s.id};
    return glTx(l, m, 16, nullptr, 0);
}
bool sendInIntent(Link &l, uint32_t lcid, uint32_t rcid, const uint8_t *data, uint32_t len) {
    for (auto &r : l.remote) {
        if (!r.valid || r.busy || r.rcid != rcid || r.size < len) continue;
        r.busy = true;
        const uint32_t h[4] = {kTxData | lcid << 16, r.id, len, 0};
        glTx(l, h, 16, data, len);
        return true;
    }
    return false;
}
void glSend(Link &l, const Chan &c, const uint8_t *data, uint32_t len) {
    if (sendInIntent(l, c.lcid, c.rcid, data, len)) return;
    for (auto &p : l.pending) {
        if (p.data) continue;
        p.data = static_cast<uint8_t *>(IOMallocData(len));
        if (!p.data) return;
        memcpy(p.data, data, len);
        p.bytes = len; p.lcid = c.lcid; p.rcid = c.rcid;
        glCmd(l, kIntentReq, c.lcid, len);
        return;
    }
    IOLog("%s: glink: no intent and the queue is full, %u bytes dropped\n", l.tag, len);
}
void retryPending(Link &l) {
    for (auto &p : l.pending)
        if (p.data && sendInIntent(l, p.lcid, p.rcid, p.data, p.bytes)) {IOFreeData(p.data, p.bytes); p.data = nullptr;}
}

// QRTR v1, then QMI (a 7-byte header, then TLVs) on it.
void qrtrSend(Link &l, uint32_t type, uint32_t srcPort, uint32_t dstNode, uint32_t dstPort, const void *payload, uint32_t len) {
    if (len > 2048) return;
    uint8_t *packet = static_cast<uint8_t *>(IOMallocData(32 + 2048));
    if (!packet) return;
    const uint32_t h[8] = {1, type, kNode, srcPort, 0, len, dstNode, dstPort};
    memcpy(packet, h, 32);
    memcpy(packet + 32, payload, len);
    const uint32_t padded = (len + 3) & ~3u;
    bzero(packet + 32 + len, padded - len);
    glSend(l, l.ipcrtr, packet, 32 + padded);
    IOFreeData(packet, 32 + 2048);
    l.qrtrOut++;
}
void qrtrCtrl(Link &l, uint32_t cmd, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t dstNode) {
    const uint32_t m[5] = {cmd, a, b, c, d};
    qrtrSend(l, cmd, kCtrl, dstNode, kCtrl, m, sizeof m);
}

// Protobuf, enough of it: varints, fixed fields, length-delimited fields.
uint8_t *pbVarint(uint8_t *p, uint64_t v) {while (v >= 0x80) {*p++ = (uint8_t)(v | 0x80); v >>= 7;} *p++ = (uint8_t)v; return p;}
uint8_t *pbFixed64(uint8_t *p, uint64_t v) {for (unsigned i = 0; i < 8; i++) *p++ = (uint8_t)(v >> (8 * i)); return p;}
struct Pb {
    const uint8_t *p, *end;
    uint32_t field, type, len;
    uint64_t value;
    const uint8_t *bytes;
    bool varint(uint64_t &v) {
        v = 0;
        for (unsigned s = 0; p < end && s < 64; s += 7) {const uint8_t b = *p++; v |= uint64_t(b & 0x7f) << s; if (!(b & 0x80)) return true;}
        return false;
    }
    bool next() {
        uint64_t key;
        if (p >= end || !varint(key)) return false;
        field = (uint32_t)(key >> 3); type = (uint32_t)(key & 7); bytes = nullptr; len = 0; value = 0;
        if (type == 0) return varint(value);
        if (type == 1) {if (end - p < 8) return false; for (unsigned i = 0; i < 8; i++) value |= uint64_t(p[i]) << (8 * i); p += 8; return true;}
        if (type == 5) {if (end - p < 4) return false; value = le32(p); p += 4; return true;}
        if (type == 2) {uint64_t n; if (!varint(n) || n > (uint64_t)(end - p)) return false; bytes = p; len = (uint32_t)n; p += n; return true;}
        return false;
    }
};
uint32_t milli(uint32_t bits);
int32_t signedMilli(uint32_t bits) {
    const uint32_t m = milli(bits & 0x7fffffffu);
    return m > 0x7fffffffu ? 0 : (bits >> 31) ? -(int32_t)m : (int32_t)m;
}
// An IEEE single as thousandths, integers only (kernel code has no floating point).
uint32_t milli(uint32_t bits) {
    const int exponent = (int)((bits >> 23) & 0xff);
    if ((bits >> 31) || !exponent || exponent == 0xff) return 0;
    uint64_t m = uint64_t((bits & 0x7fffff) | 0x800000) * 1000;
    const int shift = exponent - 150;
    if (shift >= 0) return shift > 20 ? 0xffffffffu : (uint32_t)(m << shift);
    return -shift >= 64 ? 0 : (uint32_t)(m >> -shift);
}

// sns_client_request_msg to suid: msg_id, a request with payload, susp_config {APSS, WAKEUP}; in a QMI SNS_CLIENT_REQ (0x20).
void seeRequest(Link &l, uint64_t low, uint64_t high, uint32_t msgId, const uint8_t *payload, uint32_t plen) {
    uint8_t pb[256], *p = pb;
    if (plen > 160 || !l.seeKnown) return;
    *p++ = 0x0a; *p++ = 18; *p++ = 0x09; p = pbFixed64(p, low); *p++ = 0x11; p = pbFixed64(p, high);
    *p++ = 0x15; for (unsigned i = 0; i < 4; i++) *p++ = (uint8_t)(msgId >> (8 * i));
    uint8_t inner[176], *q = inner;
    if (plen) {*q++ = 0x12; q = pbVarint(q, plen); memcpy(q, payload, plen); q += plen;}
    // sns_client_request_msg: suid 1, msg_id 2, susp_config 3 {client_proc_type APSS, delivery_type WAKEUP}, request 4 {payload 2}.
    // slpi4..16 had 3 and 4 swapped: answered (result 0) but never acted on.
    *p++ = 0x1a; *p++ = 4; *p++ = 0x08; *p++ = 0x01; *p++ = 0x10; *p++ = 0x00;
    *p++ = 0x22; p = pbVarint(p, (uint64_t)(q - inner)); memcpy(p, inner, (size_t)(q - inner)); p += q - inner;
    const uint32_t n = (uint32_t)(p - pb);
    uint8_t qmi[300];
    const uint16_t txn = l.txn++, body = (uint16_t)(3 + 2 + n);
    qmi[0] = 0; qmi[1] = (uint8_t)txn; qmi[2] = (uint8_t)(txn >> 8); qmi[3] = 0x20; qmi[4] = 0; qmi[5] = (uint8_t)body; qmi[6] = (uint8_t)(body >> 8);
    qmi[7] = 0x01; qmi[8] = (uint8_t)(n + 2); qmi[9] = (uint8_t)((n + 2) >> 8); qmi[10] = (uint8_t)n; qmi[11] = (uint8_t)(n >> 8);
    memcpy(qmi + 12, pb, n);
    qrtrSend(l, 1, kSeePort, l.seeNode, l.seePort, qmi, 12 + n);
    IOLog("s9slpi: see: request %u to %016llx%016llx, txn %u, %u bytes\n", msgId, high, low, txn, n);
}
constexpr uint64_t kSuidLookup = 0xababababababababull;

// The other sensors (2026-12-23, s9sens=<mask> in this table's order, default all): accelerometer (LSM6DSM, m/s2), gyroscope (rad/s), compass
// (AK0991x, uT) and barometer (LPS22HB, hPa) stream at the given rate (SNS_STD_SENSOR_CONFIG 513, an IEEE single in Hz); the rest answer on
// change (514): the framework's own orientation, and proximity. Values are kept in thousandths. sysctl debug.s9sens reads the table.
struct Sensor {
    const char *type; uint32_t rate;
    uint64_t low = 0, high = 0; int32_t milli[3] = {}; uint32_t values = 0, status = 0, events = 0; uint64_t ns = 0; bool known = false;
};
Sensor gSensors[] = {
    {"accel", 0x41480000 /* 12.5 */}, {"gyro", 0x41480000}, {"mag", 0x41200000 /* 10 */}, {"pressure", 0x3f800000 /* 1 */},
    {"device_orient", 0}, {"proximity", 0},
    {"pickup", 0}, {"wake_up_motion", 0},   // Samsung's detectors for lifting the phone, on while the screen is dark (sensorTick)
};
uint32_t gSensorMask = 0xff;
bool gLiftOn; uint64_t gLiftOnNs, gLiftNs;   // the two lift detectors run, since when, and the last gesture sent
volatile uint32_t gInterval[3];   // what iOS asked for, in microseconds (accel, gyro, mag); 0 until it does
uint32_t gSent[4];                // the rate each stream runs at, 0 when off
uint32_t gLight;                  // debug.s9light: a made-up light level in lux, to test auto-brightness (0 the real one)
uint32_t gTilt;                   // debug.s9tilt: a made-up accelerometer (1 portrait, 2 upside down, 3 and 4 on its sides, 5 face up), to test rotation
void seeLookup(Link &l, const char *type) {
    uint8_t pb[64], *p = pb;
    const size_t n = strlen(type);
    *p++ = 0x0a; *p++ = (uint8_t)n; memcpy(p, type, n); p += n; *p++ = 0x10; *p++ = 1;
    seeRequest(l, kSuidLookup, kSuidLookup, 512, pb, (uint32_t)(p - pb));
}

// Which way up the phone is, from gravity (thousandths of a g, iOS's axes): bit n is AppleVendorMotion usage 0x64 + n, UIDeviceOrientation's
// numbers. An iPhone 11's motion chip does this for CoreMotion. A side must win by a third, and hold for three samples (a quarter second).
void orientation(const int32_t *g) {
    static uint32_t sent, candidate, held;
    const int32_t ax = g[0] < 0 ? -g[0] : g[0], ay = g[1] < 0 ? -g[1] : g[1], az = g[2] < 0 ? -g[2] : g[2];
    uint32_t now = 0;
    if (az > 850 && ax < 400 && ay < 400) now = g[2] < 0 ? 5 : 6;
    else if (ay > 350 && ay * 3 > ax * 4) now = g[1] < 0 ? 1 : 2;
    else if (ax > 350 && ax * 3 > ay * 4) now = g[0] < 0 ? 3 : 4;
    if (!now || now == sent) {held = 0; candidate = 0; return;}
    if (now != candidate) {candidate = now; held = 0;}
    if (++held < 3) return;
    sent = now; held = 0;
    const int32_t bits = 1 << now;
    native_sensor_report(3, &bits);
    static uint32_t changes;
    if (++changes <= 40) IOLog("s9slpi: orientation %u\n", now);
}
// A wake gesture for iOS (kind 5): CoreMotion's message type 6, packed. what: 1 detected, 2 dismissed, 3 rejected, 4 about to be detected
void wakeGesture(uint8_t what) {
    struct __attribute__((packed)) {
        uint8_t type, notification, startPose, viewPose, mode, hostAwake, inferred, propertyB, propertyC, suppressed;
        uint8_t rest[16];
    } m = {6, what, 1 /* face up */, 1 /* nominal */, 1 /* normal */, 0, 0, 0, 0, 0, {}};
    static_assert(sizeof m == 26, "message type 6");
    native_sensor_report(5, reinterpret_cast<const int32_t *>(&m));
}
// The light level for iOS's auto-brightness (kind 4): with every change the sensor reports, and once a second while the screen is lit, as
// CoreBrightness averages over what it gets and the co-processor sends nothing while the light stays the same
void lightReport() {
    if (!gLight && !s9_slpi_lux_events) return;
    const uint32_t lux = gLight < 200000 ? gLight : 200000;
    const int32_t value = lux ? (int32_t)(lux * 1000) : (int32_t)(s9_slpi_lux_milli < 0x7fffffff ? s9_slpi_lux_milli : 0x7fffffff);
    native_sensor_report(4, &value);
}
Sensor *sensorOf(uint64_t low, uint64_t high) {
    for (auto &g : gSensors) if (g.known && g.low == low && g.high == high) return &g;
    return nullptr;
}

// One sns_client_event_msg.
void seeEvent(Link &l, const uint8_t *data, uint32_t len) {
    Pb top{data, data + len, 0, 0, 0, 0, nullptr};
    uint64_t low = 0, high = 0;
    while (top.next()) {
        if (top.field == 1 && top.bytes) {
            Pb s{top.bytes, top.bytes + top.len, 0, 0, 0, 0, nullptr};
            while (s.next()) {if (s.field == 1) low = s.value; else if (s.field == 2) high = s.value;}
            continue;
        }
        if (top.field != 2 || !top.bytes) continue;
        Pb e{top.bytes, top.bytes + top.len, 0, 0, 0, 0, nullptr};
        uint32_t msgId = 0; const uint8_t *payload = nullptr; uint32_t plen = 0;
        while (e.next()) {if (e.field == 1) msgId = (uint32_t)e.value; else if (e.field == 3) {payload = e.bytes; plen = e.len;}}
        if (msgId == 768 && low == kSuidLookup && high == kSuidLookup) {   // sns_suid_event
            Pb s{payload, payload + plen, 0, 0, 0, 0, nullptr};
            char name[40] = {};
            unsigned count = 0;
            while (s.next()) {
                if (s.field == 1 && s.bytes) memcpy(name, s.bytes, s.len < 39 ? s.len : 39);
                if (s.field != 2 || !s.bytes) continue;
                Pb u{s.bytes, s.bytes + s.len, 0, 0, 0, 0, nullptr};
                uint64_t ul = 0, uh = 0;
                while (u.next()) {if (u.field == 1) ul = u.value; else if (u.field == 2) uh = u.value;}
                IOLog("s9slpi: see: \"%s\" suid %016llx%016llx\n", name, uh, ul);
                for (auto &g : gSensors) {
                    if (count || g.known || strcmp(name, g.type)) continue;
                    g.low = ul; g.high = uh; g.known = true;
                    if (!g.rate && &g < &gSensors[6]) seeRequest(l, ul, uh, 514, nullptr, 0);   // the streams are started by sensorTick
                }
                if (!count++ && !strcmp(name, "ambient_light") && !l.lightKnown) {l.lightLow = ul; l.lightHigh = uh; l.lightKnown = true;}
            }
            if (!count) IOLog("s9slpi: see: no sensor of type \"%s\"\n", name);
            if (l.lightKnown && !strcmp(name, "ambient_light")) {
                seeRequest(l, l.lightLow, l.lightHigh, 514, nullptr, 0);
                PE_parse_boot_argn("s9sens", &gSensorMask, sizeof gSensorMask);
                for (unsigned i = 0; i < sizeof gSensors / sizeof gSensors[0]; i++)
                    if (gSensorMask & 1u << i) seeLookup(l, gSensors[i].type);
            }
        } else if (msgId == 1025 && l.lightKnown && low == l.lightLow && high == l.lightHigh) {   // sns_std_sensor_event
            Pb s{payload, payload + plen, 0, 0, 0, 0, nullptr};
            uint32_t first = 0, status = 0; bool have = false;
            while (s.next()) {
                if (s.field == 1 && s.type == 5 && !have) {first = (uint32_t)s.value; have = true;}
                else if (s.field == 1 && s.type == 2 && s.len >= 4 && !have) {first = le32(s.bytes); have = true;}
                else if (s.field == 2) status = (uint32_t)s.value;
            }
            s9_slpi_lux_milli = milli(first);
            absolutetime_to_nanoseconds(mach_absolute_time(), &s9_slpi_lux_ns);
            s9_slpi_lux_events = ++l.luxEvents;
            lightReport();
            if (l.luxEvents <= 10 || !(l.luxEvents % 100))
                IOLog("s9slpi: lux %u.%03u (status %u), event %u\n", s9_slpi_lux_milli / 1000, s9_slpi_lux_milli % 1000, status, l.luxEvents);
        } else if (Sensor *p = sensorOf(low, high); p >= &gSensors[6]) {   // the phone was lifted: pickup's event is 1025, wake_up_motion's 774
            Pb s{payload, payload + plen, 0, 0, 0, 0, nullptr};
            int32_t value = 0; bool have = false;
            while (s.next() && !have) {
                if (s.field == 1 && s.type == 5) {value = signedMilli((uint32_t)s.value); have = true;}
                else if (s.field == 1 && s.type == 2 && s.len >= 4) {value = signedMilli(le32(s.bytes)); have = true;}
            }
            uint64_t now; absolutetime_to_nanoseconds(mach_absolute_time(), &now);
            const bool lift = (msgId == 1025 || msgId == 774) && (value || !have);
            // proximity 1: something covers the screen (a pocket), so no gesture, as on an iPhone. Nor a detector's first word when switched on
            const bool sent = lift && s9Dark(kDarkPolls) && gSensors[5].milli[0] != 1 && now - gLiftOnNs > 500000000ull && now - gLiftNs > 2000000000ull;
            if (sent) {gLiftNs = now; wakeGesture(1);}
            p->milli[0] = value; p->ns = now;
            static uint32_t logged;
            if (++p->events && ++logged <= 200)
                IOLog("s9slpi: %s: event %u, value %d, %u bytes, proximity %d%s\n", p->type, msgId, value, plen, gSensors[5].milli[0], sent ? ", wake gesture sent" : "");
        } else if (Sensor *g = sensorOf(low, high); g && (msgId == 1025 || msgId == 776 || msgId == 769)) {   // 776 device_orient's and 769 proximity's own events
            Pb s{payload, payload + plen, 0, 0, 0, 0, nullptr};
            int32_t v[3] = {}; uint32_t n = 0;
            while (s.next()) {
                if (msgId == 1025 && s.field == 1 && s.type == 5) {if (n < 3) v[n++] = signedMilli((uint32_t)s.value);}
                else if (msgId == 1025 && s.field == 1 && s.type == 2) for (uint32_t at = 0; at + 4 <= s.len && n < 3; at += 4) v[n++] = signedMilli(le32(s.bytes + at));
                else if (msgId == 1025 && s.field == 2) g->status = (uint32_t)s.value;
                else if (msgId != 1025 && s.type == 0 && n < 3) v[n++] = (int32_t)s.value;
            }
            for (unsigned i = 0; i < 3; i++) g->milli[i] = v[i];
            g->values = n;
            const unsigned kind = (unsigned)(g - gSensors);
            if (kind < 3 && n == 3) {
                // Android's axes are iOS's; its accelerometer reads +1 g on the axis that points up, iOS's -1 g
                static const int16_t tilts[5][3] = {{0, -1000, 0}, {0, 1000, 0}, {-1000, 0, 0}, {1000, 0, 0}, {0, 0, -1000}};
                int32_t out[3];
                for (unsigned i = 0; i < 3; i++)
                    out[i] = kind == 0 ? (gTilt - 1 < 5 ? tilts[gTilt - 1][i] : (int32_t)(-(int64_t)v[i] * 1000 / 9807))
                           : kind == 1 ? (int32_t)((int64_t)v[i] * 57296 / 1000) : v[i];
                native_sensor_report(kind, out);
                if (kind == 0) orientation(out);
            }
            absolutetime_to_nanoseconds(mach_absolute_time(), &g->ns);
            if (++g->events <= 5 || (g->rate ? !(g->events % 1000) : g->events <= 200))
                IOLog("s9slpi: %s (event %u): %d %d %d (%u values, status %u), sample %u\n", g->type, msgId, v[0], v[1], v[2], n, g->status, g->events);
        } else if (++l.otherEvents <= 40) {
            IOLog("s9slpi: see: event %u from %016llx%016llx, %u bytes%s\n", msgId, high, low, plen,
                  msgId == 6 ? " (an error event)" : "");
        }
    }
}

void qmiRx(Link &l, const uint8_t *m, uint32_t n) {
    if (n < 7) return;
    const uint8_t type = m[0];
    const uint32_t msg = m[3] | m[4] << 8, txn = m[1] | m[2] << 8;
    const uint8_t *payload = nullptr; uint32_t plen = 0;
    uint64_t client = 0; uint32_t result = 0, status = 0;
    for (uint32_t at = 7; at + 3 <= n;) {
        const uint8_t t = m[at]; const uint32_t len = m[at + 1] | m[at + 2] << 8;
        if (at + 3 + len > n) break;
        const uint8_t *v = m + at + 3;
        if (type == 2 && t == 0x02 && len >= 4) status = le32(v);
        if (type == 2 && t == 0x10 && len >= 8) client = le32(v) | uint64_t(le32(v + 4)) << 32;
        if (type == 2 && t == 0x11 && len >= 4) result = le32(v);
        if (type == 4 && t == 0x02 && len >= 2) {plen = le16(v); payload = v + 2; if (plen + 2 > len) plen = len - 2;}
        at += 3 + len;
    }
    if (type == 2) IOLog("s9slpi: see: response %#x txn %u: qmi %#x, client %llu, result %u\n", msg, txn, status, client, result);
    else if (type == 4 && payload) seeEvent(l, payload, plen);
    else IOLog("s9slpi: see: qmi type %u message %#x, %u bytes\n", type, msg, n);
}

// Once a second or so, and when the screen changes: run each stream at the rate wanted (none while dark)
void sensorTick(Link &l) {
    if (!l.lightKnown) return;
    if (!s9Dark(kDarkPolls)) lightReport();
    if (const bool on = s9Dark(kDarkPolls); on != gLiftOn) {
        gLiftOn = on;
        absolutetime_to_nanoseconds(mach_absolute_time(), &gLiftOnNs);
        for (unsigned i = 6; i < 8; i++)
            if (gSensors[i].known) seeRequest(l, gSensors[i].low, gSensors[i].high, on ? 514 : 10, nullptr, 0);
    }
    for (unsigned i = 0; i < 4; i++) {
        Sensor &g = gSensors[i];
        if (!g.known) continue;
        uint32_t rate = g.rate;
        if (i < 3 && gInterval[i]) {
            static const struct {uint32_t us, bits;} steps[] = {{10000, 0x42c80000}, {20000, 0x42480000}, {40000, 0x41c80000}, {80000, 0x41480000}};
            rate = steps[0].bits;
            for (const auto &s : steps) if (gInterval[i] >= s.us) rate = s.bits;   // 100, 50, 25 or 12.5 Hz
        }
        if (s9Dark(kDarkPolls)) rate = 0;
        if (rate == gSent[i]) continue;
        gSent[i] = rate;
        uint8_t config[5] = {0x0d};
        for (unsigned b = 0; b < 4; b++) config[1 + b] = (uint8_t)(rate >> (8 * b));
        seeRequest(l, g.low, g.high, rate ? 513 : 10, rate ? config : nullptr, rate ? 5 : 0);   // 10: the client's stream off
    }
}

Link *gMssLink;   // the modem's link (s9mss=6), allocated: a third static Link pushed __DATA into a retained segment (mss8)
constexpr uint32_t kRmtfsPort = 0x4100;   // our rmtfs server's QRTR port on the modem's link
void rmtfsRx(Link &l, uint32_t node, uint32_t port, const uint8_t *m, uint32_t n);
constexpr uint32_t kQmiClientPort = 0x4101;   // our QMI client port on the modem's link (mss12)
struct MssSvc {uint32_t service, node, port;};
MssSvc gMssSvc[8] = {{2, 0, 0}, {3, 0, 0}, {11, 0, 0}, {16, 0, 0}};   // DMS, NAS, UIM, LOC
void mssQmiRx(Link &l, uint32_t port, const uint8_t *m, uint32_t n);
void qrtrRx(Link &l, const uint8_t *p, uint32_t n) {
    uint32_t type, srcNode, srcPort, dstPort, size, confirm, hdr;
    l.qrtrIn++;
    if (n >= 32 && p[0] == 1) {
        type = le32(p + 4); srcNode = le32(p + 8); srcPort = le32(p + 12); confirm = le32(p + 16); size = le32(p + 20);
        dstPort = le32(p + 28); hdr = 32;
    } else if (n >= 16 && p[0] == 3) {
        type = p[1]; confirm = p[2] & 1; hdr = 16 + p[3]; size = le32(p + 4);
        srcNode = le16(p + 8); srcPort = le16(p + 10); dstPort = le16(p + 14);
        if (srcPort == 0xffff) srcPort = kCtrl;
        if (dstPort == 0xffff) dstPort = kCtrl;
    } else {IOLog("s9slpi: qrtr: %u bytes of version %u refused\n", n, n ? p[0] : 0); return;}
    if (hdr > n || size > n - hdr) return;
    const uint8_t *body = p + hdr;
    uint32_t c[5] = {};
    if (type != 1) for (unsigned i = 0; i < 5 && 4 * i + 4 <= size; i++) c[i] = le32(body + 4 * i);
    switch (type) {
    case 1:
        if (dstPort == kSeePort) qmiRx(l, body, size);
        else if (&l == gMssLink && dstPort == kRmtfsPort) rmtfsRx(l, srcNode, srcPort, body, size);
        else if (&l == gMssLink && dstPort == kQmiClientPort) mssQmiRx(l, srcPort, body, size);
        else IOLog("s9slpi: qrtr: data for port %#x from %u:%#x\n", dstPort, srcNode, srcPort);
        if (confirm) qrtrCtrl(l, 7, kNode, dstPort, 0, 0, srcNode);
        break;
    case 2:
        l.slpiNode = srcNode;
        IOLog("s9slpi: qrtr: hello from node %u\n", srcNode);
        qrtrCtrl(l, 2, 0, 0, 0, 0, srcNode);
        if (&l == gMssLink) {   // mss9: our rmtfs (QMI service 14, version 1, instance 0), as linux-msm/rmtfs publishes it
            qrtrCtrl(l, 4, 14, 1, kNode, kRmtfsPort, srcNode);
            IOLog("s9mss: rmtfs: server 14 announced to node %u at port %#x\n", srcNode, kRmtfsPort);
        }
        break;
    case 4:
        IOLog("s9slpi: qrtr: server %u version %u instance %u at %u:%#x\n", c[1], c[2] & 0xff, c[2] >> 8, c[3], c[4]);
        if (&l == gMssLink) for (auto &s : gMssSvc) if (s.service && s.service == c[1] && !s.port) {s.node = c[3]; s.port = c[4];}
        if (c[1] == kSeeService && !l.seeKnown) {l.seeNode = c[3]; l.seePort = c[4]; l.seeKnown = true; seeLookup(l, "ambient_light");}
        break;
    case 5: IOLog("s9slpi: qrtr: server %u gone at %u:%#x\n", c[1], c[3], c[4]); break;
    default: IOLog("s9slpi: qrtr: control %u from %u:%#x\n", type, srcNode, srcPort); break;
    }
}

// ---- Stage 4: FastRPC, and the files the SLPI asks for ----
// The SLPI's sensor framework reads its registry (/mnt/vendor/persist/sensors/registry/registry/*) and the sensor configs
// (/vendor/etc/sensors/...) from the AP over FastRPC, by calling back into it: the AP attaches to the sensors PD and then serves
// the DSP's requests through adsp_listener's next2, as linux-msm/hexagonrpc's hexagonrpcd -s does (apps_std: fopen_with_env, fread,
// fseek, fclose, opendir, readdir, closedir, stat; read only). The wire formats are Linux's drivers/misc/fastrpc.c: a 40-byte message
// naming one physically contiguous buffer (remote args, invoke bufs, physical pages, the fd and crc lists, then each argument 128-byte
// aligned), a 16-byte reply. The buffer is in UEFI's MBA reserve, below 4 GiB, shared with the SSC and ADSP VMs as sdm845.dtsi's qcom,vmids ask, and read
// and written through a write-combined mapping. The files come from s9_slpi_files: "S9FS", a count, then per file the path length,
// the size, the path and the data, each padded to 4 bytes.

constexpr uint64_t kRpcMem = 0xaa1a0000;   // in S9Log's UFS_DMA reserve, past what Sdm845UfsProbe.cpp uses (0x99000)
constexpr uint32_t kRpcBytes = 0x1f000, kReadMax = 32 * 1024, kRpcPid = 2001, kRpcPd = 2, kInCap = 4096, kReplyBytes = 128 * 1024;
constexpr int32_t kAeeFailed = 1, kAeeBadParm = 14, kAeeUnsupported = 20;

struct Rpc {
    uint64_t scmPa;
    IOMemoryMap *map;
    uint8_t *va, *stage, *reply;   // va: the buffer (cached; the SLPI is not coherent); stage: where each invocation is built
    uint64_t pa, seq, ctx;
    unsigned state;          // 0 attach, 1 listener open, 2 register, 3 init2, 4 next2, 9 stopped
    uint32_t outOffset[8], outLen[8];
    uint32_t prevRctx, prevResult, prevLen;
    uint64_t invokes, requests, failures, opens, missing, reads, bytes, writeOpens, written;
    struct {int entry; uint32_t pos;} fd[32];
    struct {char path[200]; unsigned next; bool used;} dir[8];
    unsigned files;
    uint32_t entry[320];     // offsets of the file entries in the blob
};
Rpc gRpc;
bool gRpcDue;   // FastRPC's channel is open: rpcStart from the link loop at s9slpi-rpcat= seconds (150) of uptime

void put32(uint8_t *p, uint32_t v) {memcpy(p, &v, 4);}
void put64(uint8_t *p, uint64_t v) {memcpy(p, &v, 8);}
uint64_t le64(const uint8_t *p) {return le32(p) | uint64_t(le32(p + 4)) << 32;}
// The buffer is cached kernel memory and the SLPI does not snoop: cleaned to memory after each write, cleaned and invalidated before
// each read (Linux's non-coherent DMA does the same).
void cacheFlush(const uint8_t *start, uint32_t len) {
    for (uintptr_t a = reinterpret_cast<uintptr_t>(start) & ~uintptr_t(63); a < reinterpret_cast<uintptr_t>(start) + len; a += 64)
        __asm__ volatile("dc civac, %0" :: "r"(a) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}
void devWrite(uint32_t offset, const uint8_t *src, uint32_t len) {memcpy(gRpc.va + offset, src, len); cacheFlush(gRpc.va + offset, len);}
void devRead(uint32_t offset, uint8_t *dst, uint32_t len) {cacheFlush(gRpc.va + offset, len); memcpy(dst, gRpc.va + offset, len);}

// The packed files.
void fsIndex() {
    Rpc &r = gRpc;
    const uint8_t *b = s9_slpi_files;
    const size_t n = (size_t)(s9_slpi_files_end - s9_slpi_files);
    r.files = 0;
    if (n < 8 || memcmp(b, "S9FS", 4)) return;
    const uint32_t count = le32(b + 4);
    for (uint32_t at = 8, i = 0; i < count && r.files < 320 && at + 8 <= n; i++) {
        const uint32_t plen = le32(b + at), size = le32(b + at + 4);
        if (at + 8 + ((plen + 3) & ~3u) + size > n) break;
        r.entry[r.files++] = at;
        at += 8 + ((plen + 3) & ~3u) + ((size + 3) & ~3u);
    }
}
const char *fsPath(unsigned i, uint32_t *plen) {const uint8_t *e = s9_slpi_files + gRpc.entry[i]; *plen = le32(e); return reinterpret_cast<const char *>(e + 8);}
const uint8_t *fsData(unsigned i, uint32_t *size) {
    const uint8_t *e = s9_slpi_files + gRpc.entry[i];
    *size = le32(e + 4);
    return e + 8 + ((le32(e) + 3) & ~3u);
}
// The DSP's path in the packed tree's terms: /persist and /sns are /mnt/vendor/persist, /system/vendor is /vendor; "." and ".."
// and repeated slashes resolved, no trailing slash. Relative paths stay relative (nothing is packed for them).
void fsNormal(const char *in, size_t inLen, char *out, size_t cap) {
    char raw[256];
    size_t n = 0;
    struct {const char *from, *to;} alias[] = {{"/persist/", "/mnt/vendor/persist/"}, {"/sns/", "/mnt/vendor/persist/"},
                                               {"/system/vendor/", "/vendor/"}, {"/data/vendor/sensors/", "/mnt/vendor/persist/sensors/"}};
    inLen = strnlen(in, inLen);
    for (auto &a : alias) {
        const size_t f = strlen(a.from);
        if (inLen >= f && !memcmp(in, a.from, f)) {n = strlcpy(raw, a.to, sizeof raw); in += f; inLen -= f; break;}
    }
    for (size_t i = 0; i < inLen && n + 1 < sizeof raw; i++) raw[n++] = in[i];
    raw[n] = 0;
    size_t o = 0;
    out[0] = 0;
    for (const char *s = raw; *s;) {
        while (*s == '/') s++;
        const char *e = s;
        while (*e && *e != '/') e++;
        const size_t len = (size_t)(e - s);
        if (len == 1 && s[0] == '.') {}
        else if (len == 2 && s[0] == '.' && s[1] == '.') {while (o && out[o - 1] != '/') o--; if (o) o--; out[o] = 0;}
        else if (len && o + len + 2 < cap) {if (o || raw[0] == '/') out[o++] = '/'; memcpy(out + o, s, len); o += len; out[o] = 0;}
        s = e;
    }
    if (!o && raw[0] == '/') {out[0] = '/'; out[1] = 0;}
}
int fsFind(const char *path) {
    const size_t n = strlen(path);
    for (unsigned i = 0; i < gRpc.files; i++) {uint32_t pl; const char *p = fsPath(i, &pl); if (pl == n && !memcmp(p, path, n)) return (int)i;}
    return -1;
}
bool fsIsDir(const char *path) {
    const size_t n = strlen(path);
    for (unsigned i = 0; i < gRpc.files; i++) {
        uint32_t pl; const char *p = fsPath(i, &pl);
        if (pl > n && !memcmp(p, path, n) && (p[n] == '/' || (n == 1 && path[0] == '/'))) return true;
    }
    return false;
}

// FastRPC: one invocation in flight; its reply arrives through rpcRx.
struct In {const void *p; uint32_t len;};
bool rpcInvoke(Link &l, uint32_t handle, uint32_t sc, const In *in, unsigned nin, const uint32_t *outCap, unsigned nout, bool kernel) {
    Rpc &r = gRpc;
    const unsigned n = nin + nout;
    const uint32_t meta = 40 * n + 388;
    bzero(r.outLen, sizeof r.outLen);
    uint8_t *v = r.stage;
    bzero(v, meta);
    uint32_t off = (meta + 127) & ~127u;
    for (unsigned i = 0; i < n; i++) {
        const uint32_t len = i < nin ? in[i].len : outCap[i - nin];
        off = (off + 127) & ~127u;
        if (off + len > kRpcBytes) {IOLog("s9slpi: rpc: arguments too large (%u)\n", off + len); return false;}
        const uint64_t at = r.pa + off;
        put64(v + 16 * i, at);
        put64(v + 16 * i + 8, len);
        put32(v + 16 * n + 8 * i, len ? 1 : 0);
        put32(v + 16 * n + 8 * i + 4, i);
        const uint64_t first = at & ~0xfffull, last = (at + (len ? len - 1 : 0)) & ~0xfffull;
        put64(v + 24 * n + 16 * i, first);
        put64(v + 24 * n + 16 * i + 8, len ? last - first + 0x1000 : 0);
        if (i < nin) {if (len) memcpy(v + off, in[i].p, len);}
        else {r.outOffset[i - nin] = off; r.outLen[i - nin] = len; bzero(v + off, len);}
        off += len;
    }
    devWrite(0, v, (off + 3) & ~3u);
    r.ctx = (++r.seq << 16) | (1u << 8) | kRpcPd;
    uint8_t msg[40] = {};
    put32(msg, kernel ? 0 : kRpcPid);
    put32(msg + 4, kRpcPid);
    put64(msg + 8, r.ctx);
    put32(msg + 16, handle);
    put32(msg + 20, sc);
    put64(msg + 24, r.pa);
    put64(msg + 32, (off + 0xfff) & ~0xfffu);
    __asm__ volatile("dsb sy" ::: "memory");
    glSend(l, l.rpc, msg, sizeof msg);
    r.invokes++;
    return true;
}
constexpr uint32_t scalars(uint32_t method, uint32_t in, uint32_t out) {return (method & 0x1f) << 24 | (in & 0xff) << 16 | (out & 0xff) << 8;}

void rpcNext(Link &l) {
    Rpc &r = gRpc;
    uint8_t prim[16];
    put32(prim, r.prevRctx); put32(prim + 4, r.prevResult); put32(prim + 8, r.prevLen); put32(prim + 12, kInCap);
    const In in[2] = {{prim, 16}, {r.reply, r.prevLen}};
    const uint32_t out[2] = {16, kInCap};
    rpcInvoke(l, 3, scalars(4, 2, 2), in, 2, out, 2, false);
}

// One reverse request: its input buffers (length, padding to 8, data) decoded; the reply's output buffers encoded the same way into
// r.reply. Returns the call's result.
struct Out {const void *p; uint32_t len;};
int32_t serve(uint32_t handle, uint32_t sc, const uint8_t *blob, uint32_t len) {
    Rpc &r = gRpc;
    const uint32_t nIn = (sc >> 16) & 0xff, nOut = (sc >> 8) & 0xff;
    uint32_t method = (sc >> 24) & 0x1f;
    const uint8_t *buf[8] = {}; uint32_t blen[8] = {};
    uint32_t at = 0;
    for (uint32_t i = 0; i < nIn && i < 8; i++) {
        if (at + 4 > len) return kAeeBadParm;
        blen[i] = le32(blob + at); at += 4;
        if (blen[i]) {at = (at + 7) & ~7u; if (at > len || blen[i] > len - at) return kAeeBadParm; buf[i] = blob + at; at += blen[i];}
    }
    const uint8_t *prim = buf[0];
    uint32_t primLen = blen[0];
    if (method == 31 && primLen >= 4) {method = le32(prim); prim += 4; primLen -= 4;}
    auto word = [&](unsigned k) {return 4 * k + 4 <= primLen ? le32(prim + 4 * k) : 0u;};
    static uint8_t outPrim[300], zeros[1024];
    Out out[4] = {}; unsigned nout = 0;
    int32_t result = 0;
    char path[256], name[256];
    auto str = [&](unsigned i, char *to, uint32_t size) {
        const uint32_t n = buf[i] ? (blen[i] < size - 1 ? blen[i] : size - 1) : 0;
        memcpy(to, buf[i] ? (const char *)buf[i] : "", n); to[n] = 0;
    };
    bzero(outPrim, sizeof outPrim);
    if (handle == 0 && method == 0) {                       // remotectl open
        str(1, name, sizeof name);
        const uint32_t errCap = word(1) < sizeof zeros ? word(1) : sizeof zeros;
        const bool std = !strcmp(name, "apps_std");
        put32(outPrim, std ? 1 : 0); put32(outPrim + 4, std ? 0 : (uint32_t)-5);
        out[nout++] = {outPrim, 8}; out[nout++] = {zeros, errCap};
        result = std ? 0 : -5;
        IOLog("s9slpi: rpc: the SLPI opens \"%s\": %s\n", name, std ? "handle 1" : "refused");
    } else if (handle == 0 && method == 1) {                // remotectl close
        const uint32_t errCap = word(1) < sizeof zeros ? word(1) : sizeof zeros;
        out[nout++] = {outPrim, 4}; out[nout++] = {zeros, errCap};
    } else if (handle == 1 && (method == 2 || method == 3)) {   // fflush, fclose
        const uint32_t fd = word(0) - 100;
        if (method == 3 && fd < 32) r.fd[fd].entry = -1;   // -2 (a write sink) too
    } else if (handle == 1 && method == 4) {                // fread
        const uint32_t fd = word(0) - 100, cap = word(1) < kReadMax ? word(1) : kReadMax;
        if (word(1) > kReadMax) IOLog("s9slpi: rpc: fread of %u bytes cut to %u\n", word(1), kReadMax);
        static uint8_t *data;
        if (!data) data = static_cast<uint8_t *>(IOMallocData(kReadMax));
        uint32_t got = 0;
        if (fd < 32 && r.fd[fd].entry >= 0 && data) {
            uint32_t size; const uint8_t *d = fsData((unsigned)r.fd[fd].entry, &size);
            got = r.fd[fd].pos < size ? (size - r.fd[fd].pos < cap ? size - r.fd[fd].pos : cap) : 0;
            memcpy(data, d + r.fd[fd].pos, got);
            if (got < cap) bzero(data + got, cap - got);
            r.fd[fd].pos += got;
            r.reads++; r.bytes += got;
        } else result = kAeeFailed;
        put32(outPrim, got); put32(outPrim + 4, got < cap);
        out[nout++] = {outPrim, 8}; out[nout++] = {data ? data : zeros, data ? cap : 0};
    } else if (handle == 1 && method == 5) {                // fwrite(fd, data) -> written, eof
        const uint32_t fd = word(0) - 100;
        if (fd < 32 && r.fd[fd].entry == -2) {put32(outPrim, blen[1]); r.written += blen[1];}
        else result = kAeeFailed;
        out[nout++] = {outPrim, 8};
    } else if (handle == 1 && method == 9) {                // fseek
        const uint32_t fd = word(0) - 100, whence = word(2);
        const int32_t pos = (int32_t)word(1);
        if (fd < 32 && r.fd[fd].entry >= 0) {
            uint32_t size; fsData((unsigned)r.fd[fd].entry, &size);
            const int64_t base = whence == 0 ? 0 : whence == 1 ? r.fd[fd].pos : size, to = base + pos;
            if (to < 0 || to > size) result = kAeeFailed; else r.fd[fd].pos = (uint32_t)to;
        } else result = kAeeFailed;
    } else if (handle == 1 && method == 19) {               // fopen_with_env(env, delimiter, path, mode)
        char env[64], mode[16];
        str(1, env, sizeof env); str(3, path, sizeof path); str(4, mode, sizeof mode);
        fsNormal(path, strlen(path), name, sizeof name);
        const int entry = fsFind(name);
        bool writes = false;
        for (const char *m = mode; *m; m++) writes |= *m == 'w' || *m == 'a' || *m == '+';
        int fd = -1;
        for (int i = 0; i < 32 && (entry >= 0 || writes); i++) if (r.fd[i].entry == -1) {fd = i; break;}
        // Writes (the registry saving what it parsed from the JSON configs) go nowhere: the packed files stay as they are. slpi16
        // refused them, and the SLPI retried each 4 times (1040 refusals).
        if (fd < 0) result = kAeeFailed;
        else {r.fd[fd].entry = writes ? -2 : entry; r.fd[fd].pos = 0;}
        r.opens++;
        if (result) r.missing++;
        if (writes) r.writeOpens++;
        if (result || (r.opens <= 60 && !writes) || (writes && r.writeOpens <= 8))
            IOLog("s9slpi: rpc: fopen \"%s\" (\"%s\", %s): %s\n", path, env, mode, result ? "not here" : writes ? "ok, writes dropped" : "ok");
        put32(outPrim, fd >= 0 && !result ? (uint32_t)fd + 100 : 0);
        out[nout++] = {outPrim, 4};
    } else if (handle == 1 && method == 26) {               // opendir
        str(1, path, sizeof path);
        fsNormal(path, strlen(path), name, sizeof name);
        int d = -1;
        for (int i = 0; i < 8; i++) if (!r.dir[i].used) {d = i; break;}
        if (d < 0 || !fsIsDir(name)) result = kAeeFailed;
        else {r.dir[d].used = true; r.dir[d].next = 0; strlcpy(r.dir[d].path, name, sizeof r.dir[d].path);}
        IOLog("s9slpi: rpc: opendir \"%s\": %s\n", path, result ? "not here" : "ok");
        put64(outPrim, d >= 0 && !result ? (uint64_t)d + 1 : 0);
        out[nout++] = {outPrim, 8};
    } else if (handle == 1 && method == 27) {               // closedir
        const uint32_t d = word(0) - 1;
        if (d < 8) r.dir[d].used = false;
    } else if (handle == 1 && method == 28) {               // readdir: inode, name[256], is_eof
        const uint32_t d = word(0) - 1;
        if (d < 8 && r.dir[d].used) {
            const char *dp = r.dir[d].path;
            const size_t dn = strlen(dp) == 1 ? 0 : strlen(dp);
            for (; r.dir[d].next < r.files; r.dir[d].next++) {
                uint32_t pl; const char *p = fsPath(r.dir[d].next, &pl);
                if (pl <= dn + 1 || memcmp(p, dp, dn) || p[dn] != '/') continue;
                const char *rest = p + dn + 1;
                size_t nl = 0;
                while (rest + nl < p + pl && rest[nl] != '/') nl++;
                bool seen = false;   // a directory is listed once, at its first file
                for (unsigned k = 0; k < r.dir[d].next && !seen; k++) {
                    uint32_t kl; const char *kp = fsPath(k, &kl);
                    seen = kl > dn + 1 + nl && !memcmp(kp, p, dn + 1 + nl) && kp[dn + 1 + nl] == '/';
                }
                if (seen || nl > 255) continue;
                memcpy(outPrim + 4, rest, nl);
                r.dir[d].next++;
                break;
            }
            if (!outPrim[4]) put32(outPrim + 260, 1);
        } else result = kAeeFailed;
        out[nout++] = {outPrim, 264};
    } else if (handle == 1 && method == 31) {               // stat
        str(1, path, sizeof path);
        fsNormal(path, strlen(path), name, sizeof name);
        const int entry = fsFind(name);
        if (entry >= 0) {
            uint32_t size; fsData((unsigned)entry, &size);
            put64(outPrim + 16, (uint64_t)entry + 2); put32(outPrim + 24, 0100444); put32(outPrim + 28, 1); put64(outPrim + 40, size);
        } else if (fsIsDir(name)) {
            put64(outPrim + 16, 1); put32(outPrim + 24, 040555); put32(outPrim + 28, 2);
        } else result = kAeeFailed;
        if (result || r.requests <= 60) IOLog("s9slpi: rpc: stat \"%s\": %s\n", path, result ? "not here" : "ok");
        out[nout++] = {outPrim, 96};
    } else {
        result = kAeeUnsupported;
        IOLog("s9slpi: rpc: handle %u method %u (sc %#x) not served\n", handle, method, sc);
    }
    if (nout != nOut) {
        if (!result) IOLog("s9slpi: rpc: handle %u method %u wants %u output buffers, %u made\n", handle, method, nOut, nout);
        while (nout < nOut && nout < 4) out[nout++] = {zeros, 0};
        if (nout > nOut) nout = nOut;
    }
    uint32_t o = 0;
    for (unsigned i = 0; i < nout; i++) {
        if (o + 12 + out[i].len > kReplyBytes) {result = kAeeFailed; break;}
        put32(r.reply + o, out[i].len); o += 4;
        if (out[i].len) {while (o & 7) r.reply[o++] = 0; memcpy(r.reply + o, out[i].p, out[i].len); o += out[i].len;}
    }
    r.prevLen = o;
    return result;
}

void rpcStep(Link &l, int32_t retval) {
    Rpc &r = gRpc;
    const uint8_t *v = r.stage;
    switch (r.state) {
    case 0: {
        IOLog("s9slpi: rpc: attach to the sensors PD: %d\n", retval);
        static const char name[] = "adsp_default_listener";
        uint8_t prim[8]; put32(prim, sizeof name); put32(prim + 4, 256);
        const In in[2] = {{prim, 8}, {name, sizeof name}};
        const uint32_t out[2] = {8, 256};
        r.state = 1;
        rpcInvoke(l, 0, scalars(0, 2, 2), in, 2, out, 2, false);
        break;
    }
    case 1: {
        const uint32_t handle = le32(v + r.outOffset[0]), dlerr = le32(v + r.outOffset[0] + 4);
        IOLog("s9slpi: rpc: remotectl open adsp_default_listener: %d, handle %#x, dlerr %d\n", retval, handle, (int)dlerr);
        if (!retval) {r.state = 2; rpcInvoke(l, handle, scalars(0, 0, 0), nullptr, 0, nullptr, 0, false); break;}
        r.state = 3; rpcInvoke(l, 3, scalars(3, 0, 0), nullptr, 0, nullptr, 0, false);
        break;
    }
    case 2:
        IOLog("s9slpi: rpc: adsp_default_listener register: %d\n", retval);
        r.state = 3; rpcInvoke(l, 3, scalars(3, 0, 0), nullptr, 0, nullptr, 0, false);
        break;
    case 3:
        IOLog("s9slpi: rpc: adsp_listener init2: %d\n", retval);
        r.state = 4; r.prevRctx = 0; r.prevResult = 0xffffffff; r.prevLen = 0;
        rpcNext(l);
        break;
    case 4: {
        if (retval) {
            if (++r.failures <= 20) IOLog("s9slpi: rpc: next2: %d\n", retval);
            if (r.failures >= 50) {r.state = 9; IOLog("s9slpi: rpc: the listener stopped\n"); break;}
            r.prevRctx = 0; r.prevResult = 0xffffffff; r.prevLen = 0;
            rpcNext(l);
            break;
        }
        const uint32_t rctx = le32(v + r.outOffset[0]), handle = le32(v + r.outOffset[0] + 4), sc = le32(v + r.outOffset[0] + 8),
                       inLen = le32(v + r.outOffset[0] + 12);
        r.requests++;
        static uint8_t *blob;
        if (!blob) blob = static_cast<uint8_t *>(IOMallocData(kInCap));
        const uint32_t n = inLen < kInCap ? inLen : kInCap;
        if (inLen > kInCap) IOLog("s9slpi: rpc: a %u-byte request cut to %u\n", inLen, kInCap);
        memcpy(blob, v + r.outOffset[1], n);
        if (r.requests <= 8) IOLog("s9slpi: rpc: request %llu: handle %u sc %#x, %u bytes\n", r.requests, handle, sc, inLen);
        r.prevResult = (uint32_t)serve(handle, sc, blob, n);
        r.prevRctx = rctx;
        rpcNext(l);
        break;
    }
    default: break;
    }
}

void rpcRx(Link &l, const uint8_t *data, uint32_t len) {
    Rpc &r = gRpc;
    if (len < 12) {IOLog("s9slpi: rpc: a %u-byte message\n", len); return;}
    const uint64_t ctx = le64(data);
    const int32_t retval = (int32_t)le32(data + 8);
    if (ctx == 0xabcdabcd) {IOLog("s9slpi: rpc: PD notification (%d)\n", retval); return;}
    if (ctx != r.ctx) {IOLog("s9slpi: rpc: reply for ctx %#llx, waiting for %#llx\n", ctx, r.ctx); return;}
    __asm__ volatile("dsb sy" ::: "memory");
    for (unsigned i = 0; i < 8; i++) if (r.outLen[i]) devRead(r.outOffset[i], r.stage + r.outOffset[i], r.outLen[i]);
    rpcStep(l, retval);
}

// qcom_scm_assign_mem from HLOS to the VMIDs in to[] (each read-write-execute): the source list, the region and the destinations
// in one page, each list 64-byte aligned, arginfo QCOM_SCM_ARGS(7, RO, VAL, RO, VAL, RO, VAL, VAL), the arguments past the third in
// the same page with its address in x5. Returns 0, TrustZone's status (QCOM_SCM_EINVAL_ARG is -2) or the call's result.
int64_t assignTo(uint64_t pa, uint64_t size, const uint32_t *to, unsigned n) {
    Rpc &r = gRpc;
    uint8_t *page = r.stage + kRpcBytes;
    const uint64_t phys = r.scmPa;
    bzero(page, 4096);
    put32(page, 3);
    put64(page + 64, pa); put64(page + 72, size);
    for (unsigned i = 0; i < n; i++) {put32(page + 128 + 24 * i, to[i]); put32(page + 132 + 24 * i, 7);}
    put64(page + 256, 4); put64(page + 264, phys + 128); put64(page + 272, 24 * n); put64(page + 280, 0);
    devWrite(kRpcBytes, page, 4096);
    uint64_t result = 0;
    const uint64_t status = smcStd(standard(0x0c, 0x16), 0x1117, phys + 64, &result, nullptr, 16, phys, phys + 256);
    return status ? (int64_t)status : (int64_t)result;
}
// The buffer shared as sdm845.dtsi's fastrpc qcom,vmids ask (HLOS, MSS_MSA, SSC_Q6, ADSP_Q6), less MSS_MSA, else with fewer;
// slpi14's {HLOS, SSC_Q6, ADSP_Q6} got EINVAL_ARG. A page of XNU's own RAM gets the first set too, to tell the region from the call.
bool assignShared(uint64_t pa, uint64_t size) {
    // MSS_MSA (15) is left out: slpi15's {3, 15, 5, 6} never came back from TrustZone (the modem is not running).
    static const uint32_t sets[3][4] = {{3, 5, 6}, {3, 5}, {3, 6}};
    static const unsigned counts[3] = {3, 2, 2};
    bool done = false;
    for (unsigned s = 0; s < 3 && !done; s++) {
        const int64_t result = assignTo(pa, size, sets[s], counts[s]);
        IOLog("s9slpi: rpc: assign-mem %#llx+%#llx to %u VMIDs (%u, %u, ...): %lld\n", pa, size, counts[s], sets[s][0], sets[s][1], result);
        done = !result;
    }
    void *probe = IOMallocAligned(4096, 4096);
    if (probe) {
        uint64_t ppa = 0;
        IOMemoryDescriptor *d = IOMemoryDescriptor::withAddressRange(reinterpret_cast<mach_vm_address_t>(probe), 4096, kIODirectionInOut, kernel_task);
        if (d && d->prepare() == kIOReturnSuccess) {ppa = d->getPhysicalSegment(0, nullptr, kIOMemoryMapperNone); d->complete();}
        if (d) d->release();
        if (ppa) IOLog("s9slpi: rpc: control: assign-mem of XNU's page %#llx to 3 VMIDs: %lld\n", ppa, assignTo(ppa, 4096, sets[0], 3));
        // left allocated: if the control worked, the page is shared now
    }
    return done;
}

void rpcStart(Link &l) {
    Rpc &r = gRpc;
    fsIndex();
    for (auto &f : r.fd) f.entry = -1;
    // The buffer (124 KiB) and, in its last page, the SCM call's arguments: below 4 GiB, as the SLPI and TrustZone take 32-bit
    // addresses, where XNU owns no RAM (its window is all above 4 GiB; slpi6 and slpi11). So in S9Log's UFS_DMA reserve
    // (0xAA100000, 1 MiB, EfiReservedMemoryType), past the 0x99000 the UFS driver uses, mapped cached as the UFS data area is. Firmware
    // reserves are no good: UEFI's MBA reset the phone (slpi7), and the "IPA and GPU" reserve stalls every write once the PAS
    // metadata is in (slpi9, slpi10).
    r.reply = static_cast<uint8_t *>(IOMallocData(kReplyBytes));
    r.stage = static_cast<uint8_t *>(IOMallocData(kRpcBytes + 4096));
    IODeviceMemory *range = IODeviceMemory::withRange(kRpcMem, kRpcBytes + 4096);
    r.map = range ? range->map(kIOMapAnywhere | kIOMapCopybackCache) : nullptr;
    if (range) range->release();
    r.va = r.map ? reinterpret_cast<uint8_t *>(r.map->getVirtualAddress()) : nullptr;
    r.pa = kRpcMem;
    if (!r.va || !r.reply || !r.stage) {IOLog("s9slpi: rpc: no mapping or buffers\n"); r.state = 9; return;}
    bzero(r.stage, kRpcBytes + 4096);
    devWrite(0, r.stage, kRpcBytes + 4096);
    r.scmPa = r.pa + kRpcBytes;
    unsigned assign = 1;
    PE_parse_boot_argn("s9slpi-assign", &assign, sizeof assign);
    // Each risky step is logged, then waited on for 3 s, so the line leaves over USB before anything it does could reset the phone
    // (slpi7, slpi12 and slpi13 reset it before USB was up, and the reset wipes pmsg).
    IOLog("s9slpi: rpc: buffer at %#llx mapped and cleared\n", r.pa);
    IOSleep(3000);
    if (assign) {IOLog("s9slpi: rpc: hyp assign-mem...\n"); IOSleep(3000);}
    const bool assigned = assign && assignShared(r.pa, kRpcBytes);
    IOLog("s9slpi: rpc: %u files packed; buffer %#llx (%u KiB), %s\n", r.files, r.pa, kRpcBytes / 1024,
          assigned ? "shared with the DSPs" : assign ? "not shared: no FastRPC (the SLPI would fault on it and reset the phone)" : "s9slpi-assign=0");
    if (assign && !assigned) {r.state = 9; return;}
    const uint32_t pid = kRpcPid;
    const In in[1] = {{&pid, 4}};
    IOSleep(3000);
    r.state = 0;
    rpcInvoke(l, 1, scalars(0, 1, 0), in, 1, nullptr, 0, true);   // FASTRPC_RMID_INIT_ATTACH on the sensors PD
    IOLog("s9slpi: rpc: attach sent\n");
}

void rpcReport(unsigned second) {
    Rpc &r = gRpc;
    IOLog("s9slpi: rpc at %u s: state %u, %llu invocations, %llu requests (%llu opens, %llu missing, %llu reads, %llu bytes; %llu write opens, %llu bytes dropped), %llu failures\n",
          second, r.state, r.invokes, r.requests, r.opens, r.missing, r.reads, r.bytes, r.writeOpens, r.written, r.failures);
}

void aprRx(Link &l, const uint8_t *data, uint32_t len);   // the ADSP's link (below)
void adspQrtrRx(Link &l, const uint8_t *p, uint32_t n);

void glPoll(Link &l) {
    while (!l.failed) {
        const uint32_t avail = rxAvail(l);
        uint32_t m[4] = {};
        if (avail < 8) break;
        rxPeek(l, 0, m, 8);
        const uint32_t cmd = m[0] & 0xffff, p1 = m[0] >> 16, p2 = m[1];
        l.in++;
        if (cmd == kVersion || cmd == kVersionAck) {
            rxAdvance(l, 8);
            const uint32_t features = l.features & p2;
            IOLog("%s: glink: %s %u, features %#x\n", l.tag, cmd ? "version ack" : "version", p1, p2);
            if (cmd == kVersion) {l.features = features; glCmd(l, kVersionAck, 1, l.features);}
            else if (features != l.features) {l.features = features; glCmd(l, kVersion, 1, l.features);}
        } else if (cmd == kOpen) {
            const uint32_t nameLen = p2 & 0xffff, extra = (nameLen + 7) & ~7u;
            if (avail < 8 + extra) break;
            char name[33] = {};
            rxPeek(l, 8, name, nameLen < 32 ? nameLen : 32);
            rxAdvance(l, 8 + extra);
            const size_t used = strlen(l.channels);
            snprintf(l.channels + used, sizeof l.channels - used, " %s(%u)", name, p1);
            // qcom_glink_create_remote: the open acknowledged, then ours with the same name.
            Chan *c = l.adsp ? (!strcmp(name, "apr_audio_svc") ? &l.apr : !strcmp(name, "IPCRTR") ? &l.ipcrtr
                                : !strcmp(name, "glink_ssr") ? &l.ssr
                                // tone7: FastRPC left closed, as under Linux on the card (no fastrpc module): with it open the ADSP
                                // may wait on a reverse call (a module load) nothing here serves; AFE and ASM open were silent
                                : (!strcmp(name, "fastrpcglink-apps-dsp") && gAdspLevel < 4) ? &l.frpc
                                : !strcmp(name, "apr_apps2") ? &l.apps2 : nullptr)
                             : !strcmp(name, "IPCRTR") ? &l.ipcrtr : (!strcmp(name, "fastrpcglink-apps-dsp") && gLevel >= 4) ? &l.rpc : nullptr;
            if (c && !c->openRemote) {
                c->openRemote = true;
                c->rcid = p1;
                glCmd(l, kOpenAck, p1, 0);
                if (c == &l.apr && l.aprOpenSent) {IOLog("%s: glink: %s opens \"%s\" as %u (ours was sent)\n", l.tag, l.peer, name, p1); continue;}
                const uint32_t n = (uint32_t)strlen(name) + 1;
                uint32_t open[2 + 8] = {kOpen | c->lcid << 16, n};
                memcpy(&open[2], name, n);
                glTx(l, open, 8 + ((n + 7) & ~7u), nullptr, 0);
            }
            IOLog("%s: glink: %s opens \"%s\" as %u%s\n", l.tag, l.peer, name, p1, c ? "" : ", left alone");
        } else if (cmd == kOpenAck) {
            rxAdvance(l, 8);
            if (l.adsp) {
                if (p1 == l.apr.lcid && !l.apr.openAcked) {
                    l.apr.openAcked = true;
                    for (unsigned i = 0; i < 4; i++) intentAdd(l, l.apr.lcid, 4096);
                    IOLog("%s: glink: apr_audio_svc open acknowledged, intents advertised\n", l.tag);
                } else if (p1 == l.ipcrtr.lcid && !l.ipcrtr.openAcked) {
                    l.ipcrtr.openAcked = true;
                    for (unsigned i = 0; i < 5; i++) intentAdd(l, l.ipcrtr.lcid, 4096);
                    qrtrCtrl(l, 2, 0, 0, 0, 0, kBcast);
                    IOLog("%s: glink: IPCRTR open, intents advertised, QRTR hello sent\n", l.tag);
                } else if (p1 == l.apps2.lcid && !l.apps2.openAcked) {
                    l.apps2.openAcked = true;
                    for (unsigned i = 0; i < 4; i++) intentAdd(l, l.apps2.lcid, 4096);
                    IOLog("%s: glink: apr_apps2 open, intents advertised\n", l.tag);
                } else if ((p1 == l.ssr.lcid && !l.ssr.openAcked) || (p1 == l.frpc.lcid && !l.frpc.openAcked)) {
                    Chan &x = p1 == l.ssr.lcid ? l.ssr : l.frpc;
                    x.openAcked = true;
                    for (unsigned i = 0; i < 2; i++) intentAdd(l, x.lcid, 1024);
                    IOLog("%s: glink: %s open\n", l.tag, &x == &l.ssr ? "glink_ssr" : "fastrpcglink-apps-dsp");
                }
            } else if (p1 == l.ipcrtr.lcid && !l.ipcrtr.openAcked) {
                l.ipcrtr.openAcked = true;
                for (unsigned i = 0; i < 5; i++) intentAdd(l, l.ipcrtr.lcid, 4096);
                qrtrCtrl(l, 2, 0, 0, 0, 0, kBcast);
                IOLog("%s: glink: IPCRTR open, intents advertised, QRTR hello sent\n", l.tag);
            } else if (p1 == l.rpc.lcid && !l.rpc.openAcked) {
                l.rpc.openAcked = true;
                for (unsigned i = 0; i < 4; i++) intentAdd(l, l.rpc.lcid, 512);
                IOLog("%s: glink: fastrpcglink-apps-dsp open; FastRPC starts once the USB log runs\n", l.tag);
                gRpcDue = true;
            }
        } else if (cmd == kClose) {
            rxAdvance(l, 8); glCmd(l, kCloseAck, p1, 0); IOLog("%s: glink: %s closes %u\n", l.tag, l.peer, p1);
        } else if (cmd == kIntent) {
            if (p2 > l.rxBytes / 8) {l.failed = true; IOLog("%s: glink: %u intents in one message: link stopped\n", l.tag, p2); break;}
            const uint32_t padded = (8 + 8 * p2 + 7) & ~7u;
            if (avail < padded) break;
            for (uint32_t i = 0; i < p2; i++) {
                uint32_t pair[2];
                rxPeek(l, 8 + 8 * i, pair, 8);
                bool stored = false;
                for (auto &r : l.remote) if (!r.valid) {r.valid = true; r.busy = false; r.rcid = p1; r.size = pair[0]; r.id = pair[1]; stored = true; break;}
                if (!stored && !l.remoteFull) {l.remoteFull = true; IOLog("%s: glink: the remote's intent table is full; intents dropped\n", l.tag);}
            }
            rxAdvance(l, padded);
            retryPending(l);
        } else if (cmd == kRxDone || cmd == kRxDoneReuse) {
            rxAdvance(l, 8);
            for (auto &r : l.remote) if (r.valid && r.rcid == p1 && r.id == p2) {r.busy = false; if (cmd == kRxDone) r.valid = false;}
            retryPending(l);
        } else if (cmd == kIntentReq) {
            rxAdvance(l, 8);
            const uint32_t lcid = l.adsp ? (p1 == l.ipcrtr.rcid && l.ipcrtr.openRemote ? l.ipcrtr.lcid : p1 == l.ssr.rcid && l.ssr.openRemote ? l.ssr.lcid
                                   : p1 == l.frpc.rcid && l.frpc.openRemote ? l.frpc.lcid
                                   : p1 == l.apps2.rcid && l.apps2.openRemote ? l.apps2.lcid : l.apr.lcid) : p1 == l.rpc.rcid && l.rpc.openRemote ? l.rpc.lcid : l.ipcrtr.lcid;
            const bool granted = !intentAdd(l, lcid, p2 < 1024 ? 1024 : p2);
            glCmd(l, kIntentReqAck, lcid, granted);
        } else if (cmd == kIntentReqAck || cmd == kCloseAck || cmd == kSignals) {
            rxAdvance(l, 8);
            if (l.adsp && cmd == kIntentReqAck) IOLog("%s: glink: intent request on %u answered %u\n", l.tag, p1, p2);
        } else if (cmd == kReadNotif) {
            rxAdvance(l, 8); glKick(l);
        } else if (cmd == kTxData || cmd == kTxDataCont) {
            if (avail < 16) break;
            rxPeek(l, 0, m, 16);
            const uint32_t chunk = m[2], left = m[3];
            if (chunk > l.rxBytes) {l.failed = true; IOLog("%s: glink: a %u-byte chunk: link stopped\n", l.tag, chunk); break;}
            const uint32_t padded = (16 + chunk + 7) & ~7u;
            if (avail < 16 + chunk) break;
            int slot = -1;
            for (unsigned i = 0; i < l.localCount; i++) if (l.local[i].id == p2) slot = (int)i;
            if (slot < 0 || chunk > l.local[slot].size - l.local[slot].fill) {
                IOLog("%s: glink: data for intent %u (%u bytes) has no room\n", l.tag, p2, chunk);
                rxAdvance(l, padded);
                continue;
            }
            auto &s = l.local[slot];
            rxPeek(l, 16, s.data + s.fill, chunk);
            s.fill += chunk;
            rxAdvance(l, padded);
            if (!left) {
                const uint32_t length = s.fill;
                s.fill = 0;
                if (l.adsp) {
                    if (s.lcid == l.ipcrtr.lcid) adspQrtrRx(l, s.data, length);
                    else if (s.lcid == l.apr.lcid) aprRx(l, s.data, length);
                    else if (s.lcid == l.apps2.lcid) {IOLog("%s: glink: %u bytes on apr_apps2\n", l.tag, length); aprRx(l, s.data, length);}
                    else IOLog("%s: glink: %u bytes on %s: %#x %#x %#x %#x\n", l.tag, length, s.lcid == l.ssr.lcid ? "glink_ssr" : "fastrpc",
                               length >= 4 ? le32(s.data) : 0, length >= 8 ? le32(s.data + 4) : 0, length >= 12 ? le32(s.data + 8) : 0,
                               length >= 16 ? le32(s.data + 12) : 0);
                }
                else if (s.lcid == l.rpc.lcid) rpcRx(l, s.data, length);
                else qrtrRx(l, s.data, length);
                if (l.features & 1) glCmd(l, kRxDoneReuse, s.lcid, p2);
                else {
                    glCmd(l, kRxDone, s.lcid, p2);
                    s.id = ++l.nextLiid;
                    const uint32_t a[4] = {kIntent | s.lcid << 16, 1, s.size, s.id};
                    glTx(l, a, 16, nullptr, 0);
                }
            }
        } else {
            IOLog("%s: glink: command %u (%#x %#x) not understood, link stopped\n", l.tag, cmd, p1, p2);
            l.failed = true;
        }
    }
}

void linkReport(Link &l, unsigned second) {
    unsigned remote = 0;
    for (auto &r : l.remote) remote += r.valid;
    IOLog("s9slpi: at %u s: glink in %llu out %llu, IPCRTR %s, intents %u ours %u theirs, qrtr in %llu out %llu, see %s, light %s, "
          "%u lux events (now %u.%03u), %u other; channels%s\n", second, l.in, l.out, l.ipcrtr.openAcked ? "open" : l.ipcrtr.openRemote ? "half open" : "closed",
          l.localCount, remote, l.qrtrIn, l.qrtrOut, l.seeKnown ? "found" : "not found", l.lightKnown ? "found" : "not found", l.luxEvents,
          s9_slpi_lux_milli / 1000, s9_slpi_lux_milli % 1000, l.otherEvents, l.channels[0] ? l.channels : " none");
}

void linkRun() {
    Link &l = gLink;
    l.host = kHostDsps; l.kickBit = 24; l.tag = "s9slpi"; l.peer = "the SLPI";
    if (!mapWindow(l.smem, kSmemBase, kSmemSize) || !mapWindow(l.ipc, kApcsPage, 0x1000) || !mapWindow(l.mutex, kTcsrMutexSmem, 0x1000)) {
        IOLog("%s: glink: maps failed\n", l.tag);
        return;
    }
    l.kick = reinterpret_cast<volatile uint32_t *>(l.ipc.va + 0xc);
    if (!findPartition(l)) {IOLog("s9slpi: glink: no dsps partition\n"); return;}
    uint32_t size = 0;
    for (unsigned i = 0; i < 100 && !(findItem(l, 478, &l.desc, &size) && size == 32 && findItem(l, 480, &l.rx, &l.rxBytes)); i++) IOSleep(100);
    if (!l.desc || !l.rx || l.rxBytes < 1024) {IOLog("s9slpi: glink: the SLPI's descriptor or FIFO never appeared\n"); return;}
    const int64_t fifo = smemAlloc(l, 479, kFifoBytes);
    if (fifo < 0) {IOLog("s9slpi: glink: FIFO allocation: %lld\n", fifo); return;}
    l.tx = (uint32_t)fifo;
    l.features = 1;
    l.txn = 1;
    l.ipcrtr.lcid = 1;
    l.rpc.lcid = 2;
    l.w(l.desc + 8) = 0;
    l.w(l.desc + 4) = 0;
    __asm__ volatile("dsb sy" ::: "memory");
    glCmd(l, kVersion, 1, l.features);
    IOLog("s9slpi: glink: started, descriptor %#x, our FIFO %#x, theirs %#x (%u bytes)\n", l.desc, l.tx, l.rx, l.rxBytes);
    unsigned rpcAt = 150;
    PE_parse_boot_argn("s9slpi-rpcat", &rpcAt, sizeof rpcAt);
    for (unsigned tick = 1; !l.failed; tick++) {
        glPoll(l);
        if (gRpcDue) {
            uint64_t now = 0;
            absolutetime_to_nanoseconds(mach_absolute_time(), &now);
            if (now / 1000000000ull >= rpcAt) {gRpcDue = false; rpcStart(l);}
        }
        if ((tick == 3000 || tick == 6000 || tick == 12000 || tick == 24000) && l.seeKnown && !l.lightKnown) seeLookup(l, "ambient_light");
        if (tick == 500 || tick == 3000 || !(tick % 30000)) {linkReport(l, tick / 100); if (gLevel >= 4) rpcReport(tick / 100);}
        static bool wasDark;
        const bool dark = s9Dark(kDarkPolls);
        if (dark != wasDark || !(tick % 50)) {wasDark = dark; sensorTick(l);}
        if (gSensors[0].known) s9DarkSleep(kDarkPolls, 10, 250);   // not before the SLPI has its files, which come through here
        else IOSleep(10);
    }
    linkReport(l, 0);
}

// Opens the raw partition (iOS has no FAT in the kernel; retried while the disk comes up) and starts the image from it.
int startFrom(const char *path, const PasImage &image) {
    Disk disk;
    disk.ctx = vfs_context_create(nullptr);
    disk.bounce = static_cast<uint8_t *>(IOMallocData(Disk::kBounce));
    int result = -2;
    if (disk.ctx && disk.bounce) {
        unsigned attempt = 0;
        for (; attempt < 90 && vnode_open(path, FREAD, 0, 0, &disk.vp, disk.ctx); attempt++) sleepMs(2000);
        if (!disk.vp) IOLog("%s: %s never opened\n", image.tag, path);
        else {
            IOLog("%s: %s open after %u s\n", image.tag, path, attempt * 2);
            Fat fat;
            fat.tag = image.tag;
            result = fat.open(&disk) ? startPas(fat, image) : -1;
            vnode_close(disk.vp, FREAD, disk.ctx);
        }
    } else IOLog("%s: no context or buffer\n", image.tag);
    if (disk.bounce) IOFreeData(disk.bounce, Disk::kBounce);
    if (disk.ctx) vfs_context_rele(disk.ctx);
    return result;
}

// ---- The modem's MBA (s9mss=4; Sdm845Modem.cpp has the rest) ----
// mss4: mainline's q6v5_load and q6v5_mba_load for sdm845_mss. mba.mbn (image/MBA.MBN on the modem partition, 238 KB) is copied
// whole into pil_mba_region 0x96500000 (UEFI's "MBA" reserve, 2 MiB); AOP gets "load_state modem on"; Sdm845Modem.cpp raises the
// rails, clocks and reset; TrustZone hands the modem region (0x8e000000, 120 MiB) and the MBA region to MSS_MSA (VMID 15,
// read-write) through assign-mem, from a page at 0xaa1f0000 (S9Log's UFS_DMA reserve, unused there); RMB_MBA_IMAGE gets the
// MBA's address; QDSP6SS's sleep clock on, BOOT_CORE_START and BOOT_CMD 1, the boot FSM awaited (RMB 0x40 bit 0, 10 ms), then
// the PBL (RMB 0x04, 1 s, 1 = success) and the MBA (RMB 0x0c, 5 s: 1 or 2 = XPU unlocked). The modem's own image is the next stage.
constexpr uint64_t kMbaMem = 0x96500000, kMbaSize = 0x200000, kMpssMem = 0x8e000000, kMpssSize = 0x7800000, kMssScm = 0xaa1f0000;
extern "C" bool s9_mss_power(void);
extern "C" void s9_mss_regs(void);

// qcom_scm_assign_mem from the VMIDs in src[] to those in dst[] (each with its permission), from the page at kMssScm.
int64_t mssAssignVm(uint64_t pa, uint64_t size, const uint32_t *src, unsigned ns, const uint32_t (*dst)[2], unsigned nd) {
    Window w{};
    if (!mapWindow(w, kMssScm, 4096)) return -100;
    volatile uint8_t *page = reinterpret_cast<volatile uint8_t *>(w.va);
    for (unsigned i = 0; i < 4096; i++) page[i] = 0;
    auto p32 = [&](unsigned at, uint32_t v) {for (unsigned k = 0; k < 4; k++) page[at + k] = (uint8_t)(v >> (8 * k));};
    auto p64 = [&](unsigned at, uint64_t v) {for (unsigned k = 0; k < 8; k++) page[at + k] = (uint8_t)(v >> (8 * k));};
    for (unsigned i = 0; i < ns; i++) p32(4 * i, src[i]);
    p64(64, pa); p64(72, (size + 0xfff) & ~0xfffull);
    for (unsigned i = 0; i < nd; i++) {p32(128 + 24 * i, dst[i][0]); p32(132 + 24 * i, dst[i][1]);}
    p64(256, 4 * ns); p64(264, kMssScm + 128); p64(272, 24 * nd); p64(280, 0);
    __asm__ volatile("dsb sy" ::: "memory");
    unmapWindow(w);
    uint64_t result = 0;
    const uint64_t status = smcStd(standard(0x0c, 0x16), 0x1117, kMssScm + 64, &result, nullptr, 16, kMssScm, kMssScm + 256);
    return status ? (int64_t)status : (int64_t)result;
}
constexpr uint32_t kVmHlos = 3, kVmMsa = 15, kPermRw = 6, kPermRwx = 7;
const uint32_t kFromHlos[] = {kVmHlos}, kFromMsa[] = {kVmMsa}, kFromBoth[] = {kVmHlos, kVmMsa};
const uint32_t kToMsa[][2] = {{kVmMsa, kPermRw}}, kToHlos[][2] = {{kVmHlos, kPermRwx}}, kToBoth[][2] = {{kVmHlos, kPermRwx}, {kVmMsa, kPermRw}};
int64_t mssAssign(uint64_t pa, uint64_t size) {return mssAssignVm(pa, size, kFromHlos, 1, kToMsa, 1);}

// mss6 (s9mss=5): mainline's q6v5_mpss_load after the MBA. The metadata (modem.mdt whole: ELF header, 24 program headers, the hash
// segment packed after them; 8028 bytes) goes to kMssMeta, MSS_MSA's alone while the MBA checks it (command 1, status 3); then the
// modem region is taken back and shared (HLOS and MSS_MSA) while modem.bNN go in at p_paddr - 0x8e000000, each one followed by
// RMB_PMI_CODE_LENGTH (the first by the code start and command 2); then the region is MSS_MSA's alone and the MBA finishes (status 4).
constexpr uint64_t kMssMeta = 0xaa1d0000, kMssMetaMax = 0x4000;
int mssLoad(Fat &fat, uint32_t imageDir, volatile uint32_t *rmb) {
    auto R = [&](uint32_t o) -> volatile uint32_t & {return rmb[o / 4];};
    bool directory = false;
    uint32_t mdtFirst = 0, mdtSize = 0;
    if (!fat.find(imageDir, "MODEM   MDT", &mdtFirst, &mdtSize, &directory) || directory || mdtSize < 52 || mdtSize > kMssMetaMax) return -11;
    uint8_t *mdt = static_cast<uint8_t *>(IOMallocData(mdtSize));
    if (!mdt) return -12;
    int result = 0;
    do {
        if (fat.readChain(mdtFirst, mdt, mdtSize) != mdtSize || memcmp(mdt, "\x7f" "ELF", 4) || mdt[4] != 1) {result = -13; break;}
        const uint32_t phoff = le32(mdt + 28), phnum = le16(mdt + 44);
        if (le16(mdt + 42) != 32 || phnum < 2 || phnum > 64 || phoff + 32 * phnum > mdtSize) {result = -15; break;}
        auto ph = [&](unsigned i, unsigned f) {return le32(mdt + phoff + 32 * i + 4 * f);};
        auto valid = [&](unsigned i) {return ph(i, 0) == 1 && ((ph(i, 6) >> 24) & 7) != 2 && ph(i, 5);};
        uint64_t lo = ~0ull;
        for (unsigned i = 0; i < phnum; i++) if (valid(i) && ph(i, 3) < lo) lo = ph(i, 3);
        R(0x18) = 0;                                            // RMB_PMI_CODE_LENGTH: the validator starts over
        {
            Window m{};
            if (!mapWindow(m, kMssMeta, kMssMetaMax)) {result = -17; break;}
            volatile uint8_t *mb = reinterpret_cast<volatile uint8_t *>(m.va);
            for (uint32_t b = 0; b < kMssMetaMax; b++) mb[b] = b < mdtSize ? mdt[b] : 0;
            __asm__ volatile("dsb sy" ::: "memory");
            unmapWindow(m);
        }
        int64_t a = mssAssignVm(kMssMeta, mdtSize, kFromHlos, 1, kToMsa, 1);
        IOLog("s9mss: modem.mdt %u bytes, %u headers, lowest %#llx; metadata to MSS_MSA: %lld\n", mdtSize, phnum, lo, a);
        if (a) {result = -18; break;}
        R(0x10) = (uint32_t)kMssMeta;
        R(0x08) = 1;                                            // RMB_CMD_META_DATA_READY
        int32_t status = 0;
        unsigned ms = 0;
        for (; ms < 1000; ms++) {status = (int32_t)R(0x0c); if (status == 3 || status < 0) break; sleepMs(1);}
        a = mssAssignVm(kMssMeta, mdtSize, kFromMsa, 1, kToHlos, 1);
        IOLog("s9mss: metadata: MBA status %d after %u ms%s; taken back: %lld\n", status, ms, status == 3 ? " (authenticated)" : "", a);
        if (status != 3) {result = -19; break;}
        a = mssAssignVm(kMpssMem, kMpssSize, kFromMsa, 1, kToHlos, 1);
        const int64_t b = mssAssignVm(kMpssMem, kMpssSize, kFromHlos, 1, kToBoth, 2);
        IOLog("s9mss: modem region back: %lld, shared: %lld\n", a, b);
        if (b) {result = -20; break;}
        Window region{};
        if (!mapWindow(region, kMpssMem, kMpssSize)) {result = -22; break;}
        volatile uint8_t *dst = reinterpret_cast<volatile uint8_t *>(region.va);
        uint8_t *buffer = static_cast<uint8_t *>(IOMallocData(Disk::kBounce));
        uint64_t size = 0;
        unsigned loaded = 0;
        for (unsigned i = 0; buffer && i < phnum && !result; i++) {
            if (!valid(i)) continue;
            const uint64_t place = ph(i, 3) - kMpssMem, file = ph(i, 4), mem = ph(i, 5);
            if (ph(i, 3) < kMpssMem || file > mem || place + mem > kMpssSize) {result = -23; break;}
            uint64_t done = 0;
            if (file) {
                char name[12] = {'M', 'O', 'D', 'E', 'M', ' ', ' ', ' ', 'B', (char)('0' + i / 10), (char)('0' + i % 10), 0};
                uint32_t first = 0, bytes = 0;
                if (!fat.find(imageDir, name, &first, &bytes, &directory) || bytes < file) {IOLog("s9mss: segment %u: no file\n", i); result = -24; break;}
                uint32_t c = first;
                while (c && done < file) {
                    size_t n = file - done < fat.cluster ? (size_t)(file - done) : fat.cluster;
                    if (n > Disk::kBounce) n = Disk::kBounce;
                    if (fat.disk->read(fat.at(c), buffer, n)) {result = -25; break;}
                    size_t k = 0;
                    if (!((place + done) & 7)) for (; k + 8 <= n; k += 8) *reinterpret_cast<volatile uint64_t *>(dst + place + done + k) = *reinterpret_cast<const uint64_t *>(buffer + k);
                    for (; k < n; k++) dst[place + done + k] = buffer[k];
                    done += n;
                    if (done < file) c = fat.next(c);
                }
                if (!result && done != file) result = -26;
            }
            uint64_t z = done;
            for (; !result && z < mem && ((place + z) & 7); z++) dst[place + z] = 0;
            for (; !result && z + 8 <= mem; z += 8) *reinterpret_cast<volatile uint64_t *>(dst + place + z) = 0;
            for (; !result && z < mem; z++) dst[place + z] = 0;
            if (result) break;
            __asm__ volatile("dsb sy" ::: "memory");
            size += mem;
            if (!R(0x18)) {R(0x14) = (uint32_t)kMpssMem; R(0x08) = 2;}   // RMB_PMI_CODE_START (relocatable), RMB_CMD_LOAD_READY
            R(0x18) = (uint32_t)size;
            const int32_t s = (int32_t)R(0x0c);
            loaded++;
            if (s < 0) {IOLog("s9mss: segment %u: MBA status %d\n", i, s); result = -27; break;}
        }
        if (buffer) IOFreeData(buffer, Disk::kBounce);
        unmapWindow(region);
        IOLog("s9mss: %u segments, %#llx bytes, result %d, MBA status %d\n", loaded, size, result, (int32_t)R(0x0c));
        if (result) break;
        a = mssAssignVm(kMpssMem, kMpssSize, kFromBoth, 2, kToMsa, 1);
        IOLog("s9mss: modem region to MSS_MSA: %lld\n", a);
        if (a) {result = -28; break;}
        for (ms = 0; ms < 10000; ms++) {status = (int32_t)R(0x0c); if (status == 4 || status < 0) break; sleepMs(1);}
        IOLog("s9mss: MBA status %d after %u ms%s\n", status, ms, status == 4 ? " (authentication complete: the modem runs)" : "");
        if (status != 4) result = -29;
    } while (false);
    IOFreeData(mdt, mdtSize);
    return result;
}

void mssLinkRun();
void mssThread(void *, wait_result_t) {
    unsigned stage = 0;
    PE_parse_boot_argn("s9mss", &stage, sizeof stage);
    Disk disk;
    disk.ctx = vfs_context_create(nullptr);
    disk.bounce = static_cast<uint8_t *>(IOMallocData(Disk::kBounce));
    Fat fat;
    fat.tag = "s9mss";
    uint32_t imageDir = 0;
    uint8_t *mba = nullptr;
    uint32_t mbaSize = 0;
    if (disk.ctx && disk.bounce) {
        unsigned attempt = 0;
        for (; attempt < 90 && vnode_open("/dev/disk0s17", FREAD, 0, 0, &disk.vp, disk.ctx); attempt++) sleepMs(2000);
        if (disk.vp) {
            uint32_t size = 0, first = 0;
            bool directory = false;
            if (fat.open(&disk) && fat.find(0, "IMAGE      ", &imageDir, &size, &directory) && directory &&
                fat.find(imageDir, "MBA     MBN", &first, &mbaSize, &directory) && !directory && mbaSize && mbaSize <= 0x100000) {
                mba = static_cast<uint8_t *>(IOMallocData(mbaSize));
                if (mba && fat.readChain(first, mba, mbaSize) != mbaSize) {IOFreeData(mba, mbaSize); mba = nullptr;}
            }
        }
    }
    auto finish = [&]() {
        if (disk.vp) vnode_close(disk.vp, FREAD, disk.ctx);
        if (disk.bounce) IOFreeData(disk.bounce, Disk::kBounce);
        if (disk.ctx) vfs_context_rele(disk.ctx);
    };
    if (!mba) {IOLog("s9mss: mba.mbn not read off the modem partition\n"); finish(); return;}
    IOLog("s9mss: mba.mbn: %u bytes, %s\n", mbaSize, !memcmp(mba, "\x7f" "ELF", 4) ? "ELF" : "not ELF");
    {
        Window region{};
        if (!mapWindow(region, kMbaMem, kMbaSize)) {IOLog("s9mss: mba region map failed\n"); IOFreeData(mba, mbaSize); finish(); return;}
        volatile uint8_t *dst = reinterpret_cast<volatile uint8_t *>(region.va);
        for (uint32_t i = 0; i < mbaSize; i++) dst[i] = mba[i];
        __asm__ volatile("dsb sy" ::: "memory");
        unmapWindow(region);
    }
    IOFreeData(mba, mbaSize);
    IOLog("s9mss: qmp load_state modem on: %d\n", qmpLoadState("{class: image, res: load_state, name: modem, val: on}"));
    if (!s9_mss_power()) {IOLog("s9mss: power, clocks or reset failed; stopped\n"); s9_mss_regs(); finish(); return;}
    const int64_t mpss = mssAssign(kMpssMem, kMpssSize);
    IOLog("s9mss: assign-mem modem region to MSS_MSA: %lld\n", mpss);
    const int64_t mbaAssign = mssAssign(kMbaMem, kMbaSize);
    IOLog("s9mss: assign-mem MBA region to MSS_MSA: %lld\n", mbaAssign);
    if (mpss || mbaAssign) {IOLog("s9mss: stopped before the core start\n"); finish(); return;}
    Window q6{}, rmb{};
    if (!mapWindow(q6, 0x04080000, 0x1000) || !mapWindow(rmb, 0x04180000, 0x1000)) {IOLog("s9mss: qdsp6/rmb map failed\n"); finish(); return;}
    auto Q = [&](uint32_t o) -> volatile uint32_t & {return *reinterpret_cast<volatile uint32_t *>(q6.va + o);};
    auto R = [&](uint32_t o) -> volatile uint32_t & {return *reinterpret_cast<volatile uint32_t *>(rmb.va + o);};
    R(0x00) = (uint32_t)kMbaMem;                            // RMB_MBA_IMAGE
    Q(0x3c) = Q(0x3c) | 1u;                                 // QDSP6SS_SLEEP clock on
    unsigned i = 0;
    for (; i < 200 && (Q(0x3c) >> 31); i++) IODelay(1);
    IOLog("s9mss: sleep clock %s (%#x)\n", (Q(0x3c) >> 31) ? "stayed off" : "on", Q(0x3c));
    Q(0x400) = 1;                                           // BOOT_CORE_START
    Q(0x404) = 1;                                           // BOOT_CMD
    for (i = 0; i < 10000 && !(R(0x40) & 1u); i++) IODelay(1);
    IOLog("s9mss: boot FSM %s after %u us (mss status %#x)\n", (R(0x40) & 1u) ? "done" : "not done", i, R(0x40));
    // mss4 panicked (an SError) in QDSP6SS and TCSR reads after this point: once the MBA runs only RMB is the AP's, as in mainline.
    unmapWindow(q6);
    uint32_t pbl = 0;
    for (i = 0; i < 1000 && !(pbl = R(0x04)); i++) sleepMs(1);
    IOLog("s9mss: PBL status %#x after %u ms%s\n", pbl, i, pbl == 1 ? " (success)" : "");
    int32_t status = 0;
    for (i = 0; pbl == 1 && i < 5000 && !(status = (int32_t)R(0x0c)); i++) sleepMs(1);
    IOLog("s9mss: MBA status %d after %u ms%s\n", status, i,
          status == 1 ? " (XPU unlocked)" : status == 2 ? " (XPU unlocked, scribbled)" : status < 0 ? " (error)" : "");
    if (stage >= 5 && (status == 1 || status == 2)) {
        const int loaded = mssLoad(fat, imageDir, reinterpret_cast<volatile uint32_t *>(rmb.va));
        IOLog("s9mss: modem image: %d\n", loaded);
        status = (int32_t)R(0x0c);
    }
    finish();
    // mss7: the modem's own start, seen from SMEM: its APPS<->MODEM partition (host 1) gains SMP2P's and GLINK's items as the
    // modem's kernel comes up (as the SLPI's and ADSP's did).
    if (stage == 5 && status >= 1) watchPartition(60, 1, "s9mss");
    if (stage >= 6 && status == 4) mssLinkRun();
    for (unsigned s = 10; s <= 60; s += 10) {
        sleepMs(10000);
        IOLog("s9mss: %u s on: mba status %d, mss status %#x, pbl %#x\n", s, (int32_t)R(0x0c), R(0x40), R(0x04));
    }
    unmapWindow(rmb);
}

volatile bool gAdspBusy;   // the ADSP's start runs first when both are on: one PAS sequence and one QMP message at a time

void slpiThread(void *, wait_result_t) {
    for (unsigned waited = 0; gAdspBusy && waited < 300; waited++) sleepMs(1000);
    int result = startFrom("/dev/disk0s16", kSlpiImage);
    IOLog("s9slpi: start: %d\n", result);
    if (result) return;
    if (gLevel >= 3) linkRun();
    else watchPartition(20);
}
// ---- The ADSP (s9adsp=; off by default) ----
// Audio, layer 1 (unixnu-s9plus/HANDOFF-ios27-usable.md, "Audio"). s9adsp=2 starts the audio DSP as stage 2 starts the SLPI, as
// mainline's sdm845_adsp_resource: PAS peripheral 1, AOP told "load_state adsp on", firmware image/adsp.mdt + adsp.bNN on the modem
// partition (/dev/disk0s17, sda17 in Lineage, FAT). The image links at 0x8c500000 (mainline's sdm845 adsp_mem) and spans exactly
// 32 MiB; it goes to 0x97800000, UEFI's "Samsung Reserved 6" (32 MiB, mainline starqltechn's adsp_mem). Its metadata (7.6 KB) goes
// to 0xaa1c0000, in S9Log's UFS_DMA reserve past the UFS driver's 0x99000 and the SLPI's FastRPC buffer (0xaa1a0000, 124 KiB). Then
// the APPS<->ADSP SMEM partition (hosts 0/2) is watched for 30 s: SMP2P's and GLINK's items appearing there mean the ADSP runs.
// s9adsp=3 talks to it instead: GLINK and APR, below.
constexpr uint64_t kAdspMeta = 0xaa1c0000, kAdspMetaMax = 0x4000, kAdspMem = 0x97800000, kAdspMemSize = 0x2000000;
constexpr uint32_t kAdspPas = 1, kHostAdsp = 2;
const PasImage kAdspImage{"s9adsp", "adsp", "ADSP    ", kAdspPas, kAdspMeta, kAdspMetaMax, kAdspMem, kAdspMemSize,
                          "{class: image, res: load_state, name: adsp, val: on}"};

// ---- The ADSP's link (s9adsp=3): GLINK, then APR ----
// The same GLINK as the SLPI's stage 3, on the APPS<->ADSP partition (host 2) and kicked through APCS IPC bit 8 (mainline sdm845.dtsi:
// glink-edge "lpass", mboxes <&apss_shared 8>, remote pid 2). Its one channel is apr_audio_svc (mainline apr.c, qcom,apr-v2), opened
// by us if the ADSP hasn't after 2 s. APR as mainline apr.c and q6core.c: a 20-byte header (hdr_field, size, source svc/domain/port,
// destination svc/domain/port, token, opcode), APPS domain 5, ADSP domain 4, the core service 3. q6core's AVCS_CMD_ADSP_EVENT_GET_STATE
// is asked once a second until the ADSP answers ready (1); then AVCS_GET_VERSIONS lists the services it has (AFE 4, ASM 7, ADM 8...).
extern unsigned gAdspLevel;
constexpr uint32_t kAprDomainApps = 5, kAprDomainAdsp = 4, kAprSvcCore = 3;
constexpr uint32_t kAvcsGetState = 0x0001290c, kAvcsGetStateRsp = 0x0001290d, kAvcsGetVersions = 0x00012905, kAvcsGetVersionsRsp = 0x00012906,
                   kAprBasicRsp = 0x000110e8;
Link gAdspLink;

void aprSendTo(Link &l, uint32_t svc, uint16_t srcPort, uint16_t dstPort, uint32_t opcode, uint32_t token, const void *payload,
               uint32_t plen) {
    uint8_t m[20 + 128] = {};
    if (plen > 128) return;
    const uint32_t size = 20 + plen;
    // APR_HDR_FIELD(APR_MSG_TYPE_SEQ_CMD, APR_HDR_LEN(20), 0). SEQ_CMD is 2 (EVENT 0, CMD_RSP 1, NSEQ_CMD 3). Until tone20 this
    // was 1, a response: the ADSP ran every command but sent no APR_BASIC_RSP_RESULT, so only commands with their own reply
    // opcode (memory map, ADM open, versions) were ever answered.
    const uint16_t field = (2u << 8) | ((20u >> 2) << 4);
    memcpy(m, &field, 2);
    m[2] = (uint8_t)size; m[3] = (uint8_t)(size >> 8);
    m[4] = (uint8_t)svc; m[5] = kAprDomainApps;               // source: svc, domain, port
    memcpy(m + 6, &srcPort, 2);
    m[8] = (uint8_t)svc; m[9] = kAprDomainAdsp;               // destination
    memcpy(m + 10, &dstPort, 2);
    memcpy(m + 12, &token, 4);
    memcpy(m + 16, &opcode, 4);
    if (plen) memcpy(m + 20, payload, plen);
    glSend(l, l.apr, m, size);
    l.aprOut++;
}
void aprSend(Link &l, uint32_t svc, uint32_t opcode, uint32_t token, const void *payload, uint32_t plen) {
    aprSendTo(l, svc, 0, 0, opcode, token, payload, plen);
}
bool toneRx(Link &l, uint32_t opcode, const uint8_t *pl, uint32_t plen);
bool micRx(uint32_t opcode, uint32_t token, const uint8_t *pl, uint32_t plen);

void aprRx(Link &l, const uint8_t *d, uint32_t n) {
    l.aprIn++;
    if (n < 20) {IOLog("%s: apr: %u-byte packet\n", l.tag, n); return;}
    const uint32_t hlen = ((d[0] >> 4) & 0xf) * 4, opcode = le32(d + 16), token = le32(d + 12);
    const uint8_t *pl = d + (hlen >= 20 && hlen <= n ? hlen : 20);
    const uint32_t plen = n - (uint32_t)(pl - d);
    auto w = [&](uint32_t i) {return 4 * i + 4 <= plen ? le32(pl + 4 * i) : 0u;};
    if (opcode == kAprBasicRsp && plen >= 4 && le32(pl) == 0x000100e6)
        IOLog("%s: apr: afe answered a probe: to svc %u port %#x, status %#x\n", l.tag, d[8], le16(d + 10), plen >= 8 ? le32(pl + 4) : 0);
    if (micRx(opcode, token, pl, plen) || toneRx(l, opcode, pl, plen)) return;
    if (opcode == kAvcsGetStateRsp) {
        if (w(0) != l.aprReady || l.aprStateAsks <= 2) IOLog("%s: apr: core state %u (ask %u)\n", l.tag, w(0), l.aprStateAsks);
        l.aprReady = w(0);
    } else if (opcode == kAvcsGetVersionsRsp) {
        const uint32_t count = w(1);
        IOLog("%s: apr: versions: build %#x, %u services\n", l.tag, w(0), count);
        for (uint32_t i = 0; i < count && i < 40 && 8 + 8 * i + 8 <= plen; i += 4) {
            char line[160] = {};
            for (uint32_t k = i; k < count && k < i + 4 && 8 + 8 * k + 8 <= plen; k++) {
                const size_t used = strlen(line);
                snprintf(line + used, sizeof line - used, " svc %#x v%u", w(2 + 2 * k), w(3 + 2 * k));
            }
            IOLog("%s: apr:  %s\n", l.tag, line);
        }
    } else if (opcode == kAprBasicRsp) {
        IOLog("%s: apr: basic response to %#x: status %#x (from svc %u, to svc %u port %#x, token %u)\n", l.tag, w(0), w(1), d[4], d[8],
              le16(d + 10), token);
    } else {
        IOLog("%s: apr: opcode %#x from svc %u domain %u, token %u, %u bytes: %#x %#x %#x %#x\n", l.tag, opcode, d[4], d[5], token, plen,
              w(0), w(1), w(2), w(3));
    }
}

// The service locator (adsp3), as mainline's qcom_pd_mapper and pd-mapper: QRTR service 64 (SERVREG_LOCATOR), announced to the ADSP
// with qmi_add_server's version word 0x101; GET_DOMAIN_LIST (0x21) answered from the phone's own adspr.jsn and adspua.jsn (the modem
// partition's image/): msm/adsp/root_pd (instance 74: tms/servreg) and msm/adsp/audio_pd (74: tms/servreg, avs/audio). Without it
// the ADSP registers no QRTR service and APR never answers (apr1, adsp2: 5 minutes, nothing).
constexpr uint32_t kLocService = 64, kLocPort = 0x4002;
struct PdDomain {const char *name; uint32_t instance; const char *services[3];};
const PdDomain kAdspDomains[] = {{"msm/adsp/root_pd", 74, {"tms/servreg"}}, {"msm/adsp/audio_pd", 74, {"tms/servreg", "avs/audio"}}};

void locatorRx(Link &l, uint32_t srcNode, uint32_t srcPort, const uint8_t *q, uint32_t n) {
    if (n < 7) return;
    const uint32_t qtype = q[0], txn = le16(q + 1), msg = le16(q + 3);
    char service[66] = {};
    uint32_t offset = 0;
    for (uint32_t at = 7; at + 3 <= n;) {
        const uint32_t type = q[at], len = le16(q + at + 1);
        if (at + 3 + len > n) break;
        if (type == 1) memcpy(service, q + at + 3, len < 65 ? len : 65);
        if (type == 0x10 && len >= 4) offset = le32(q + at + 3);
        at += 3 + len;
    }
    if (qtype != 0 || msg != 0x21) {
        IOLog("s9adsp: locator: message %#x (type %u) from %u:%#x not handled\n", msg, qtype, srcNode, srcPort);
        return;
    }
    uint8_t r[512] = {};
    uint32_t at = 7;
    auto tlv = [&](uint8_t type, uint32_t len) {r[at] = type; r[at + 1] = (uint8_t)len; r[at + 2] = (uint8_t)(len >> 8); at += 3;};
    tlv(0x02, 4); at += 4;                                   // result 0, error 0
    unsigned total = 0;
    for (auto &d : kAdspDomains) for (auto s : d.services) if (s && !strcmp(s, service)) total++;
    tlv(0x10, 2); r[at] = (uint8_t)total; at += 2;           // total_domains
    tlv(0x11, 2); r[at] = 1; at += 2;                        // db_rev_count
    const uint32_t listAt = at;
    at += 3;
    r[at++] = 0;                                             // the entries' count, filled below
    unsigned listed = 0, index = 0;
    for (auto &d : kAdspDomains) {
        bool match = false;
        for (auto s : d.services) if (s && !strcmp(s, service)) match = true;
        if (!match || index++ < offset) continue;
        const uint32_t len = (uint32_t)strlen(d.name);
        r[at++] = (uint8_t)len; memcpy(r + at, d.name, len); at += len;
        memcpy(r + at, &d.instance, 4); at += 4;
        r[at++] = 0;                                         // service_data_valid
        at += 4;                                             // service_data
        listed++;
    }
    r[listAt + 3] = (uint8_t)listed;
    const uint32_t listLen = at - listAt - 3;
    r[listAt] = 0x12; r[listAt + 1] = (uint8_t)listLen; r[listAt + 2] = (uint8_t)(listLen >> 8);
    r[0] = 2; r[1] = (uint8_t)txn; r[2] = (uint8_t)(txn >> 8); r[3] = 0x21; r[4] = 0;
    r[5] = (uint8_t)(at - 7); r[6] = (uint8_t)((at - 7) >> 8);
    qrtrSend(l, 1, kLocPort, srcNode, srcPort, r, at);
    IOLog("s9adsp: locator: \"%s\" (offset %u) from %u:%#x: %u of %u domains\n", service, offset, srcNode, srcPort, listed, total);
}

// The ADSP's QRTR, logged (adsp2): what it announces and what it looks up from us. Only hello and flow control are answered.
// tone3: the two QMI clients mainline runs before any AFE command (sdm845 + the S9 tree):
// - SLIMbus (drivers/slimbus/qcom-ngd-ctrl.c): service 769 (0x301) instance 0; SELECT_INSTANCE (0x20: TLV 1 instance 0, TLV 0x10 mode 2,
//   the ADSP is master), then POWER (0x21: TLV 1 pm_req 2, active). The ADSP powers the LPASS audio core and the bus for it.
// - PDR (drivers/soc/qcom/pdr_interface.c): the servreg notifier, service 66 instance 74; REGISTER_LISTENER (0x20: TLV 1 enable 1,
//   TLV 2 "msm/adsp/audio_pd"); its answer has the PD's state (TLV 0x10, 0x1fffffff up). State indications (0x22) are acked (0x23).
// tone2 found AFE silent from its first command (ASM answered its memory map); these are what Linux had done by then.
constexpr uint32_t kSlimPort = 0x4003, kPdrPort = 0x4004;
struct QmiClients {
    uint32_t slimNode, slimPort, pdrNode, pdrPort;
    unsigned slimStep;          // 0 none, 1 select sent, 2 power sent, 3 powered, 9 failed
    unsigned pdrStep;           // 0 none, 1 sent, 2 answered, 9 failed
    uint32_t pdState;
    uint16_t txn;
} gQmi;
void qmiSend(Link &l, uint32_t srcPort, uint32_t node, uint32_t port, uint16_t msg, const uint8_t *tlvs, uint16_t len) {
    uint8_t m[160] = {};
    if (len > 150) return;
    m[0] = 0;   // request
    const uint16_t txn = ++gQmi.txn;
    memcpy(m + 1, &txn, 2); memcpy(m + 3, &msg, 2); memcpy(m + 5, &len, 2);
    memcpy(m + 7, tlvs, len);
    qrtrSend(l, 1, srcPort, node, port, m, 7u + len);
}
uint8_t *tlv32(uint8_t *p, uint8_t type, uint32_t v) {*p++ = type; *p++ = 4; *p++ = 0; memcpy(p, &v, 4); return p + 4;}
void slimStart(Link &l) {
    uint8_t b[16], *e = tlv32(tlv32(b, 1, 0), 0x10, 2);
    qmiSend(l, kSlimPort, gQmi.slimNode, gQmi.slimPort, 0x20, b, (uint16_t)(e - b));
    gQmi.slimStep = 1;
    IOLog("s9adsp: slimbus: select instance 0, the ADSP master, sent\n");
}
void pdrStart(Link &l) {
    const char path[] = "msm/adsp/audio_pd";
    uint8_t b[40] = {1, 1, 0, 1, 2, (uint8_t)(sizeof path - 1), 0};
    memcpy(b + 7, path, sizeof path - 1);
    qmiSend(l, kPdrPort, gQmi.pdrNode, gQmi.pdrPort, 0x20, b, (uint16_t)(7 + sizeof path - 1));
    gQmi.pdrStep = 1;
    IOLog("s9adsp: pdr: listener for msm/adsp/audio_pd registered\n");
}
// A QMI message to one of our client ports: its result TLV (2) and, for PDR, its state
void qmiClientRx(Link &l, uint32_t srcNode, uint32_t srcPort, uint32_t dstPort, const uint8_t *q, uint32_t n) {
    if (n < 7) return;
    const uint32_t qtype = q[0], msg = le16(q + 3);
    uint32_t result = ~0u, error = 0, state = ~0u, ackTxn = 0;
    for (uint32_t at = 7; at + 3 <= n;) {
        const uint32_t type = q[at], len = le16(q + at + 1);
        if (at + 3 + len > n) break;
        const uint8_t *v = q + at + 3;
        if (type == 2 && len >= 4 && qtype == 2) {result = le16(v); error = le16(v + 2);}
        if (type == 0x10 && len >= 4) state = le32(v);
        if (qtype == 4 && type == 1 && len >= 4) state = le32(v);   // indication: TLV 1 state, 2 path, 3 transaction
        if (qtype == 4 && type == 3 && len >= 2) ackTxn = le16(v);
        at += 3 + len;
    }
    if (dstPort == kSlimPort) {
        IOLog("s9adsp: slimbus: answer to %#x: result %u error %u\n", msg, result, error);
        if (result) {gQmi.slimStep = 9; return;}
        if (msg == 0x20 && gQmi.slimStep == 1) {
            uint8_t b[8], *e = tlv32(b, 1, 2);
            qmiSend(l, kSlimPort, gQmi.slimNode, gQmi.slimPort, 0x21, b, (uint16_t)(e - b));
            gQmi.slimStep = 2;
            IOLog("s9adsp: slimbus: power active sent\n");
        } else if (msg == 0x21 && gQmi.slimStep == 2) gQmi.slimStep = 3;
    } else if (dstPort == kPdrPort) {
        if (qtype == 2) {
            gQmi.pdState = state;
            gQmi.pdrStep = result ? 9 : 2;
            IOLog("s9adsp: pdr: listener answer: result %u error %u, audio_pd state %#x\n", result, error, state);
        } else {
            IOLog("s9adsp: pdr: indication %#x: audio_pd state %#x, transaction %u; acked\n", msg, state, ackTxn);
            if (state != ~0u) gQmi.pdState = state;
            const char path[] = "msm/adsp/audio_pd";
            uint8_t b[40] = {1, (uint8_t)(sizeof path - 1), 0};
            memcpy(b + 3, path, sizeof path - 1);
            uint8_t *e = b + 3 + sizeof path - 1;
            *e++ = 2; *e++ = 2; *e++ = 0; *e++ = (uint8_t)ackTxn; *e++ = (uint8_t)(ackTxn >> 8);
            qmiSend(l, kPdrPort, gQmi.pdrNode, gQmi.pdrPort, 0x23, b, (uint16_t)(e - b));
        }
    }
    (void)srcNode; (void)srcPort;
}

// tone5: the SLIMbus satellite. Once the ADSP has powered SLIMbus (it is the framer), it sends the APPS NGD a MASTER_CAPABILITY
// message and waits for REPORT_SATELLITE (Linux: "SLIM SAT: Rcvd master capability", 1 s into its boot; the WCD9340 enumerates
// after). AFE owns SLIMbus's ports; tone1-tone4 found it silent from its first command while ASM answers, so it may be waiting for
// this. Mainline (qcom-ngd-ctrl.c) moves NGD messages by BAM DMA; Qualcomm's downstream driver (slim-msm-ngd.c) can also use the
// NGD's own registers, which this does, polled: TX words at NGD + 0x30, RX at + 0x70, NGD_INT_STAT + 0x14 (bit 30 RX_MSG_RCVD,
// 31 TX_MSG_SENT, 25 TX_NACKED_2, 27 MSG_TX_INVAL), cleared at + 0x18. The NGD for APPS is NGD 1, at the controller + 0x1000
// (slim-ngd@171c0000). Its registers are touched only after the ADSP has accepted the power request, as Linux does.
constexpr uint64_t kSlimCtrl = 0x171c0000;
Window gNgd;
uint32_t gCodec;   // the WCD9340's logical address on SLIMbus (0xcf), 0 until the manager has told it
// The codec's registers, the first step to the microphones: value elements over SLIMbus (REQUEST_VALUE 0x60, CHANGE_VALUE 0x68, REPLY_VALUE 0x64; message layout as
// qcom-ngd-ctrl.c and messaging.c), 256 at a time in a window at 0x800 whose first register picks the page (drivers/mfd/wcd934x.c). Only from the link's
// thread, which is the one that reads the NGD. A read: 0 to 0xff, or negative. A write: 0 or negative.
uint32_t gCodecIfc;   // its interface device's (0xce): the ports
uint8_t ngdTid() {static uint8_t tid = 0x80; if (++tid < 0x80) tid = 0x80; return tid;}   // away from the address queries'
// Sends words (n of them) and, with answer, waits for the message of that code with this transaction id: its fifth byte. 0 for a message only sent.
int ngdExchange(const uint32_t *words, unsigned n, uint8_t answer, uint8_t tid) {
    if (!gNgd.va) return -1;
    auto rd = [&](uint32_t o) {return *reinterpret_cast<volatile uint32_t *>(gNgd.va + 0x1000 + o);};
    auto wr = [&](uint32_t o, uint32_t v) {__asm__ volatile("dsb sy" ::: "memory"); *reinterpret_cast<volatile uint32_t *>(gNgd.va + 0x1000 + o) = v; __asm__ volatile("dsb sy" ::: "memory");};
    wr(0x18, 1u << 31 | 1u << 25 | 1u << 27);
    for (unsigned i = 0; i < n; i++) wr(0x30 + 4 * i, words[i]);
    bool sent = false;
    for (unsigned us = 0; us < 20000; us += 20) {
        const uint32_t stat = rd(0x14);
        if (stat & (1u << 25 | 1u << 27)) {wr(0x18, stat & ~(1u << 30)); return stat & (1u << 25) ? -2 : -3;}   // refused, invalid
        if (stat & (1u << 31)) {wr(0x18, 1u << 31); sent = true; if (!answer) return 0;}
        if (stat & (1u << 30)) {
            uint32_t m[10] = {rd(0x70)};
            const uint32_t len = m[0] & 0x1f, mc = (m[0] >> 8) & 0x7f;
            for (uint32_t i = 1; i < 10 && i < ((len + 4) >> 2); i++) m[i] = rd(0x70 + 4 * i);
            wr(0x18, 1u << 30);
            if (answer && mc == answer && (m[0] >> 24) == tid) return (int)(m[1] & 0xff);
            if (((m[0] >> 5) & 7) == 6 && !mc) {wr(0x30, 0xd9ff01c7u); wr(0x34, 0x000101c5u);}   // MASTER_CAPABILITY: as ngdPoll
        }
        IODelay(20);
    }
    return sent ? -4 : -5;   // no answer, never sent
}
// One byte of a device's value elements. Length 6 both ways: three of header, then the element code and the value, or the transaction's id and the element code
int slimValue(bool write, uint32_t device, uint32_t offset, uint8_t value) {
    if (!device) return -1;
    const uint32_t ec = 1u << 3 | (offset & 0xfff) << 4;   // one byte
    const uint8_t tid = ngdTid();
    const uint32_t w[2] = {6u | (write ? 0x68u : 0x60u) << 8 | device << 16 | (write ? ec & 0xff : (uint32_t)tid) << 24, write ? ec >> 8 | (uint32_t)value << 8 : ec};
    return ngdExchange(w, 2, write ? 0 : 0x64, tid);
}
// A message to the bus manager, the ADSP (SLIM_USR_MC_*, destination-referred, to 0xff), which it acknowledges (0x25). tidAt: where the bytes want the id
int slimManager(uint8_t code, uint8_t *bytes, unsigned n, unsigned tidAt) {
    const uint8_t tid = bytes[tidAt] = ngdTid();
    uint32_t w[4] = {(n + 3) | 2u << 5 | (uint32_t)code << 8 | 0xffu << 16};
    if (n > 13) return -1;
    memcpy((uint8_t *)w + 3, bytes, n);
    const int got = ngdExchange(w, (n + 3 + 3) / 4, 0x25, tid);
    return got < 0 ? got : 0;
}
int codecPage(uint32_t reg) {
    static int page = -1;
    if (page == (int)(reg >> 8)) return 0;
    page = -1;
    const int error = slimValue(true, gCodec, 0x800, (uint8_t)(reg >> 8));
    if (!error) page = (int)(reg >> 8);
    return error;
}
int codecRead(uint32_t reg) {const int e = codecPage(reg); return e ? e : slimValue(false, gCodec, 0x800 + (reg & 0xff), 0);}
int codecWrite(uint32_t reg, uint8_t value) {const int e = codecPage(reg); return e ? e : slimValue(true, gCodec, 0x800 + (reg & 0xff), value);}
int codecUpdate(uint32_t reg, uint8_t mask, uint8_t value) {
    const int old = codecRead(reg);
    if (old < 0) return old;
    const uint8_t now = (uint8_t)((old & ~mask) | (value & mask));
    return now == old ? 0 : codecWrite(reg, now);
}
// tone13: the NGD read on every tone tick too, after the satellite's first 6 s: Linux takes its messages by interrupt all along,
// and if the ADSP (the bus manager) sends the satellite something when AFE starts and waits, AFE would hang as it does
void ngdPoll(Link &l) {
    if (!gNgd.va) return;
    auto rd = [&](uint32_t o) {return *reinterpret_cast<volatile uint32_t *>(gNgd.va + 0x1000 + o);};
    auto wr = [&](uint32_t o, uint32_t v) {__asm__ volatile("dsb sy" ::: "memory"); *reinterpret_cast<volatile uint32_t *>(gNgd.va + 0x1000 + o) = v; __asm__ volatile("dsb sy" ::: "memory");};
    static unsigned seen;
    const uint32_t stat = rd(0x14);
    if (!stat) return;
    if (stat & (1u << 30)) {
        uint32_t m[10] = {rd(0x70)};
        const uint32_t len = m[0] & 0x1f;
        for (uint32_t i = 1; i < 10 && i < ((len + 4) >> 2); i++) m[i] = rd(0x70 + 4 * i);
        wr(0x18, 1u << 30);
        const uint32_t mt = (m[0] >> 5) & 7, mc = (m[0] >> 8) & 0x7f;
        if (seen++ < 40)
            IOLog("s9adsp: ngd poll: rx mt %u mc %#x len %u: %08x %08x %08x %08x (status %#x)\n", mt, mc, len, m[0], m[1], m[2], m[3], rd(4));
        if (mt == 6 && mc == 0) {wr(0x30, 0xd9ff01c7u); wr(0x34, 0x000101c5u); IOLog("s9adsp: ngd poll: master capability again; reported\n");}
    }
    if (stat & ~(1u << 30)) {
        if (seen++ < 40) IOLog("s9adsp: ngd poll: int stat %#x, status %#x\n", stat, rd(4));
        wr(0x18, stat & ~(1u << 30));
    }
}
void ngdSatellite(Link &l) {
    Window &w = gNgd;
    if (!w.va && !mapWindow(w, kSlimCtrl, 0x3000)) {IOLog("s9adsp: ngd: no mapping\n"); return;}
    auto rd = [&](uint32_t o) {return *reinterpret_cast<volatile uint32_t *>(w.va + 0x1000 + o);};
    auto wr = [&](uint32_t o, uint32_t v) {__asm__ volatile("dsb sy" ::: "memory"); *reinterpret_cast<volatile uint32_t *>(w.va + 0x1000 + o) = v; __asm__ volatile("dsb sy" ::: "memory");};
    const uint32_t ver = *reinterpret_cast<volatile uint32_t *>(w.va);
    IOLog("s9adsp: ngd: controller version %#x; ngd cfg %#x status %#x rx msgq cfg %#x int en %#x stat %#x\n", ver, rd(0), rd(4), rd(8),
          rd(0x10), rd(0x14));
    wr(0x18, rd(0x14));
    wr(0x10, 0xfe000000u | 1u << 24);                 // DEF_NGD_INT_MASK and RECFG_DONE: they latch in INT_STAT; the line isn't handled
    wr(0, (rd(0) & ~6u) | 1u);                        // enabled, without the message queues (register mode)
    IOLog("s9adsp: ngd: enabled in register mode: cfg %#x status %#x\n", rd(0), rd(4));
    bool reported = false;
    for (unsigned ms = 0; ms < 6000; ms++) {
        if (ms == 200) {s9_codec_power(); IOLog("s9adsp: ngd: codec powered at %u ms; status %#x\n", ms, rd(4)); ms += 40;}
        // tone10: ask the manager (the ADSP) for the codec's and its interface's logical addresses, as qcom_slim_ngd_get_laddr:
        // DEST_REFERRED_USER (2) ADDR_QUERY (0xd) to 0xff, length 10, then the tid and the 6-byte enumeration address (instance,
        // device index, product 0x250, manufacturer 0x217: "slim217,250" is hex; Lineage's elemental-addr 00 01 50 02 17 02). The ADDR_REPLY (0xe) carries tid, address, logical address (all f's: absent)
        if (ms == 400 || ms == 600 || ms == 3000 || ms == 5000) {
            const uint32_t dev = ms == 600 ? 0 : 1, tid = ms / 200;
            wr(0x30, 0x00ff0d4au | tid << 24);
            wr(0x34, dev << 8 | 0x50u << 16 | 0x02u << 24);
            wr(0x38, 0x0217u);
            IOLog("s9adsp: ngd: at %u ms: address query for %s (tid %u)\n", ms, dev ? "the codec" : "its interface", tid);
        }
        const uint32_t stat = rd(0x14);
        if (stat & (1u << 30)) {
            uint32_t m[10] = {rd(0x70)};
            const uint32_t len = m[0] & 0x1f;
            for (uint32_t i = 1; i < 10 && i < ((len + 4) >> 2); i++) m[i] = rd(0x70 + 4 * i);
            wr(0x18, 1u << 30);
            const uint32_t mt = (m[0] >> 5) & 7, mc = (m[0] >> 8) & 0x7f;
            IOLog("s9adsp: ngd: at %u ms: rx mt %u mc %#x len %u: %08x %08x %08x %08x\n", ms, mt, mc, len, m[0], m[1], m[2], m[3]);
            // ADDR_REPLY: tid, the 6-byte enumeration address, the logical address
            const uint8_t *b = reinterpret_cast<const uint8_t *>(m);
            if (mt == 6 && mc == 0xe && b[4] == 0 && b[5] <= 1 && b[10] && b[10] != 0xff) (b[5] ? gCodec : gCodecIfc) = b[10];
            if (mt == 6 && mc == 0 && !reported) {   // MASTER_CAPABILITY: REPORT_SATELLITE to the manager (0xff), magic, version 1, protocol 1
                wr(0x30, 0xd9ff01c7u);
                wr(0x34, 0x000101c5u);
                reported = true;
                IOLog("s9adsp: ngd: master capability; satellite reported\n");
            }
        }
        if (stat & ((1u << 31) | (1u << 25) | (1u << 27) | (1u << 26) | (1u << 29) | (1u << 24) | (1u << 28))) {
            IOLog("s9adsp: ngd: at %u ms: int stat %#x (%s%s%s%s), status %#x\n", ms, stat, stat & (1u << 31) ? "tx sent " : "",
                  stat & (1u << 25) ? "tx nacked " : "", stat & (1u << 27) ? "tx invalid " : "", stat & (1u << 24) ? "reconfig done" : "", rd(4));
            wr(0x18, stat & ~(1u << 30));
        }
        IODelay(1000);
    }
    IOLog("s9adsp: ngd: after 6 s: cfg %#x status %#x (logical address %s), int stat %#x\n", rd(0), rd(4), rd(4) & 2 ? "assigned" : "none",
          rd(0x14));
    if (gCodec) {   // nothing but the page is written
        const int id[4] = {codecRead(0x21), codecRead(0x22), codecRead(0x23), codecRead(0x24)};
        IOLog("s9mic: codec at %#x: chip id bytes %d %d %d %d (a WCD9340 says 0 or 1, 0, 8, 1)\n", gCodec, id[0], id[1], id[2], id[3]);
    } else IOLog("s9mic: the codec's address didn't come\n");
}

// tone14: the ADSP's own log. Qualcomm's diag over QRTR (msm-4.9 diagfwd_socket.c): service 0x1001, the raw instance
// (peripheral << 6) | type, LPASS being peripheral 1: the apps serve CNTL 0x40 and DATA 0x42. On CNTL each packet is
// {u32 id, u32 data length, data}: the ADSP sends its feature mask (8); we answer ours (8: bit 0 mask support, bit 6 the apps
// do HDLC, so it sends plain frames), real-time mode (3, DIAGMODE: version 1, sleep vote 1, real time 1), and, just before the
// first audio command, an F3 mask (11: stream 1, status 2 "all enabled", one mask word). F3 messages then come on DATA,
// framed 0x7e, version 1, u16 length, packet, 0x7e (or HDLC if it ignores bit 6), as DIAG_EXT_MSG_F (0x79): cmd, ts type,
// nargs, drops, u64 time, u16 line, u16 ssid, u32 mask, u32 args[nargs], format, file.
constexpr uint32_t kDiagService = 0x1001, kDiagCntlPort = 0x4005, kDiagDataPort = 0x4006;
struct {uint32_t node, port; bool feature, masked; unsigned f3, other, shown, lost, ranges; uint16_t first[32], last[32];} gDiag;
void diagCntl(Link &l, const uint32_t *m, uint32_t n) {if (gDiag.port) qrtrSend(l, 1, kDiagCntlPort, gDiag.node, gDiag.port, m, n);}
void diagMask(Link &l) {
    if (!gDiag.port || gDiag.masked) return;
    gDiag.masked = true;
    // tone16: with mask centralization, one VALID (3) mask per SSID range the ADSP reported (control 24), each SSID MED and up
    static uint8_t m[19 + 4 * 256];
    unsigned sent = 0;
    for (unsigned r = 0; r < gDiag.ranges; r++) {
        uint32_t count = (uint32_t)gDiag.last[r] - gDiag.first[r] + 1;
        if (count > 256) count = 256;
        const uint32_t id = 11, len = 11 + 4 * count;
        const uint16_t first = gDiag.first[r], last = (uint16_t)(gDiag.first[r] + count - 1);
        memcpy(m, &id, 4); memcpy(m + 4, &len, 4); m[8] = 1; m[9] = 3; m[10] = 0;
        memcpy(m + 11, &first, 2); memcpy(m + 13, &last, 2); memcpy(m + 15, &count, 4);
        for (uint32_t i = 0; i < count; i++) {const uint32_t word = 0x1e; memcpy(m + 19 + 4 * i, &word, 4);}
        qrtrSend(l, 1, kDiagCntlPort, gDiag.node, gDiag.port, m, 19 + 4 * count);
        sent++;
    }
    IOLog("s9adsp: diag: F3 masks sent for %u SSID ranges (medium and up)\n", sent);
}
void diagPacket(const uint8_t *q, uint32_t n) {
    if (!n) return;
    if (q[0] != 0x79 || n < 20) {
        // tone17: what the rest are: a count by command code, and the first few of each code dumped
        static unsigned byCode[256];
        gDiag.other++;
        // tone18: QShrink terse messages (0x92): cmd, ts type, nargs, drops, u64 time, u16 line, u16 ssid, u32 mask, u32 hash of
        // the format (whose text isn't in the image), u32 args[nargs]. The args (opcodes, ports, results) are readable.
        if (q[0] == 0x92 && n >= 24) {
            byCode[0x92]++;
            const uint32_t nargs = q[2];
            uint32_t a[6] = {};
            for (uint32_t i = 0; i < nargs && i < 6 && 24 + 4 * i + 4 <= n; i++) a[i] = le32(q + 24 + 4 * i);
            if (gDiag.shown < 450) {
                gDiag.shown++;
                IOLog("s9adsp: q %u:%u %08x %u| %x %x %x %x %x %x\n", le16(q + 14), le16(q + 12), le32(q + 20), nargs, a[0], a[1], a[2], a[3], a[4], a[5]);
            } else gDiag.lost++;
            return;
        }
        if (byCode[q[0]]++ < 3 && gDiag.shown < 400) {
            gDiag.shown++;
            uint32_t w[8] = {};
            for (uint32_t i = 0; i < 8 && 4 * i < n; i++) for (uint32_t k = 0; k < 4 && 4 * i + k < n; k++) w[i] |= (uint32_t)q[4 * i + k] << (8 * k);
            IOLog("s9adsp: diag pkt %#x (%u bytes): %08x %08x %08x %08x %08x %08x %08x %08x\n", q[0], n, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
        }
        if (gDiag.other == 300 || gDiag.other == 3000) {
            for (unsigned c = 0; c < 256; c++) if (byCode[c]) IOLog("s9adsp: diag: code %#x x%u\n", c, byCode[c]);
        }
        return;
    }
    gDiag.f3++;
    const uint32_t nargs = q[2], line = le16(q + 12), ssid = le16(q + 14);
    uint32_t at = 20 + 4 * nargs;
    if (at >= n) return;
    char fmt[120] = {}, file[40] = {};
    uint32_t k = 0;
    for (; at < n && q[at] && k < sizeof fmt - 1; at++) fmt[k++] = (q[at] >= 32 && q[at] < 127) ? (char)q[at] : '.';
    while (at < n && q[at]) at++;
    at++;
    k = 0;
    for (; at < n && q[at] && k < sizeof file - 1; at++) file[k++] = (q[at] >= 32 && q[at] < 127) ? (char)q[at] : '.';
    if (gDiag.shown >= 400) {gDiag.lost++; return;}
    gDiag.shown++;
    uint32_t a[4] = {};
    for (uint32_t i = 0; i < nargs && i < 4; i++) a[i] = le32(q + 20 + 4 * i);
    IOLog("s9adsp: f3 %s:%u [%u] %s | %#x %#x %#x %#x\n", file, line, ssid, fmt, a[0], a[1], a[2], a[3]);
}
void diagDataRx(const uint8_t *p, uint32_t n) {
    static uint8_t buf[2048];
    uint32_t i = 0;
    while (i < n) {
        if (p[i] == 0x7e && i + 4 <= n && p[i + 1] == 1) {   // plain frame
            const uint32_t len = le16(p + i + 2);
            if (i + 4 + len > n) break;
            diagPacket(p + i + 4, len);
            i += 4 + len + 1;
            continue;
        }
        uint32_t k = 0;                                       // HDLC: unescape to 0x7e, drop the CRC
        for (; i < n && p[i] != 0x7e; i++) {
            uint8_t c = p[i];
            if (c == 0x7d && i + 1 < n) c = p[++i] ^ 0x20;
            if (k < sizeof buf) buf[k++] = c;
        }
        i++;
        if (k > 2) diagPacket(buf, k - 2);
    }
}
void diagRx(Link &l, uint32_t srcNode, uint32_t srcPort, uint32_t dstPort, const uint8_t *b, uint32_t n) {
    if (dstPort == kDiagDataPort) {
        static unsigned packets;
        if (!packets++) IOLog("s9adsp: diag: first data, %u bytes: %02x %02x %02x %02x %02x %02x %02x %02x\n", n, n > 0 ? b[0] : 0,
                              n > 1 ? b[1] : 0, n > 2 ? b[2] : 0, n > 3 ? b[3] : 0, n > 4 ? b[4] : 0, n > 5 ? b[5] : 0, n > 6 ? b[6] : 0, n > 7 ? b[7] : 0);
        diagDataRx(b, n);
        return;
    }
    if (!gDiag.port) {gDiag.node = srcNode; gDiag.port = srcPort;}
    const uint32_t id = n >= 4 ? le32(b) : 0;
    IOLog("s9adsp: diag: cntl %u (%u bytes) from %u:%#x%s%#x\n", id, n, srcNode, srcPort, id == 8 ? ", its features " : " ",
          id == 8 && n >= 16 ? le32(b + 12) : 0);
    if (id == 24 && n >= 16) {
        const uint32_t count = le32(b + 12);
        for (uint32_t i = 0; i < count && gDiag.ranges < 32 && 16 + 4 * i + 4 <= n; i++) {
            gDiag.first[gDiag.ranges] = (uint16_t)le16(b + 16 + 4 * i);
            gDiag.last[gDiag.ranges] = (uint16_t)le16(b + 18 + 4 * i);
            gDiag.ranges++;
        }
        IOLog("s9adsp: diag: %u SSID ranges, the first %u-%u\n", gDiag.ranges, gDiag.first[0], gDiag.last[0]);
    }
    if (id == 8 && !gDiag.feature) {
        gDiag.feature = true;
        // tone15: as msm-4.9's apps send it, less what isn't served here: mask support, apps HDLC, mask centralization, sockets
        const uint32_t feature[4] = {8, 8, 4, 1u | 1u << 6 | 1u << 11 | 1u << 13};
        diagCntl(l, feature, sizeof feature);
        const uint32_t mode[11] = {3, 36, 1, 1, 1, 0, 0, 0, 0, 0, 0};
        diagCntl(l, mode, sizeof mode);
        IOLog("s9adsp: diag: feature mask and real-time mode sent\n");
    }
}

void adspQrtrRx(Link &l, const uint8_t *p, uint32_t n) {
    uint32_t type, srcNode, srcPort, dstNode, dstPort, size, confirm, hdr;
    l.qrtrIn++;
    if (n >= 32 && p[0] == 1) {
        type = le32(p + 4); srcNode = le32(p + 8); srcPort = le32(p + 12); confirm = le32(p + 16); size = le32(p + 20);
        dstNode = le32(p + 24); dstPort = le32(p + 28); hdr = 32;
    } else if (n >= 16 && p[0] == 3) {
        type = p[1]; confirm = p[2] & 1; hdr = 16 + p[3]; size = le32(p + 4);
        srcNode = le16(p + 8); srcPort = le16(p + 10); dstNode = le16(p + 12); dstPort = le16(p + 14);
        if (srcPort == 0xffff) srcPort = kCtrl;
        if (dstPort == 0xffff) dstPort = kCtrl;
    } else {IOLog("s9adsp: qrtr: %u bytes of version %u refused\n", n, n ? p[0] : 0); return;}
    if (hdr > n || size > n - hdr) return;
    const uint8_t *body = p + hdr;
    uint32_t c[5] = {};
    if (type != 1) for (unsigned i = 0; i < 5 && 4 * i + 4 <= size; i++) c[i] = le32(body + 4 * i);
    switch (type) {
    case 1: {
        // QMI: flags, transaction (16), message id (16), length (16), then TLVs
        const uint32_t qtype = size > 0 ? body[0] : 0, txn = size >= 3 ? le16(body + 1) : 0, msg = size >= 5 ? le16(body + 3) : 0;
        if (dstPort == kDiagCntlPort || dstPort == kDiagDataPort) {
            diagRx(l, srcNode, srcPort, dstPort, body, size);
            if (confirm) qrtrCtrl(l, 7, kNode, dstPort, 0, 0, srcNode);
            break;
        }
        IOLog("s9adsp: qrtr: data %u bytes from %u:%#x to %u:%#x; qmi type %u txn %u msg %#x; %#x %#x %#x\n", size, srcNode, srcPort,
              dstNode, dstPort, qtype, txn, msg, size >= 11 ? le32(body + 7) : 0, size >= 15 ? le32(body + 11) : 0, size >= 19 ? le32(body + 15) : 0);
        if (dstPort == kLocPort) locatorRx(l, srcNode, srcPort, body, size);
        if (dstPort == kSlimPort || dstPort == kPdrPort) qmiClientRx(l, srcNode, srcPort, dstPort, body, size);
        if (confirm) qrtrCtrl(l, 7, kNode, dstPort, 0, 0, srcNode);
        break;
    }
    case 2:
        IOLog("s9adsp: qrtr: hello from node %u; the service locator announced\n", srcNode);
        qrtrCtrl(l, 2, 0, 0, 0, 0, srcNode);
        qrtrCtrl(l, 4, kLocService, 0x101, kNode, kLocPort, srcNode);
        if (gAdspLevel == 4) {
            qrtrCtrl(l, 4, kDiagService, 0x40, kNode, kDiagCntlPort, srcNode);
            qrtrCtrl(l, 4, kDiagService, 0x42, kNode, kDiagDataPort, srcNode);
            IOLog("s9adsp: diag: control and data servers announced\n");
        }
        break;
    case 4:
        IOLog("s9adsp: qrtr: server %u version %u instance %u at %u:%#x\n", c[1], c[2] & 0xff, c[2] >> 8, c[3], c[4]);
        if (c[1] == 769 && (c[2] >> 8) == 0) {gQmi.slimNode = c[3]; gQmi.slimPort = c[4];}
        if (c[1] == 66 && (c[2] >> 8) == 74) {gQmi.pdrNode = c[3]; gQmi.pdrPort = c[4];}
        break;
    case 5: IOLog("s9adsp: qrtr: server %u gone at %u:%#x\n", c[1], c[3], c[4]); break;
    case 10: IOLog("s9adsp: qrtr: lookup from %u:%#x for service %u instance %#x\n", srcNode, srcPort, c[1], c[2]); break;
    default: IOLog("s9adsp: qrtr: control %u from %u:%#x (%#x %#x %#x)\n", type, srcNode, srcPort, c[1], c[2], c[3]); break;
    }
}

// What the ADSP says about itself (adsp4): its SMP2P item 443 (mainline smp2p.c: '$SMP', version and features, local and remote pid,
// total and valid entries, flags, then 16-byte names with a 32-bit value each; in "master-kernel" bit 0 is fatal, 1 ready,
// 2 handover, 3 stop-ack) and the crash reason, SMEM item 423 in the global partition (hosts 0xfffe).
void adspSelfReport(Link &l) {
    uint32_t at = 0, size = 0;
    if (findItem(l, 443, &at, &size) && size >= 24) {
        const uint32_t counts = l.w(at + 12), valid = counts >> 16;
        IOLog("s9adsp: smp2p 443: %#x, pids %#x, entries %u of %u, flags %#x\n", l.w(at + 4), l.w(at + 8), valid, counts & 0xffff, l.w(at + 16));
        for (uint32_t i = 0; i < valid && i < 16 && 20 + 20 * i + 20 <= size; i++) {
            char name[17] = {};
            for (unsigned k = 0; k < 16; k++) name[k] = (char)(l.w(at + 20 + 20 * i + (k & ~3u)) >> (8 * (k & 3)));
            IOLog("s9adsp: smp2p 443:   \"%s\" = %#x\n", name, l.w(at + 20 + 20 * i + 16));
        }
    } else IOLog("s9adsp: smp2p 443 not found\n");
    const uint32_t part = l.part, partSize = l.partSize, table = kSmemSize - 0x1000, entries = l.w(table + 8);
    for (uint32_t i = 0; i < entries && i < 64; i++) {
        const uint32_t e = table + 32 + 48 * i;
        if (l.w(e + 12) == 0xfffefffe) {l.part = l.w(e); l.partSize = l.w(e + 4);}
    }
    if (l.part != part && findItem(l, 423, &at, &size) && size) {
        char reason[161] = {};
        for (uint32_t k = 0; k < 160 && k < size; k++) reason[k] = (char)(l.w(at + (k & ~3u)) >> (8 * (k & 3)));
        for (auto &c : reason) if (c && (c < 32 || c > 126)) c = '.';
        IOLog("s9adsp: crash reason (item 423, %u bytes): \"%s\"\n", size, reason);
    } else IOLog("s9adsp: no crash reason (item 423)\n");
    l.part = part; l.partSize = partSize;
}

void adspLinkReport(Link &l, unsigned second) {
    unsigned remote = 0;
    for (auto &r : l.remote) remote += r.valid;
    // adsp7: the ADSP's receive intents per channel (valid/busy) and our sends waiting for one
    const Chan *chans[] = {&l.ipcrtr, &l.apr, &l.ssr, &l.frpc};
    const char *names[] = {"IPCRTR", "apr", "ssr", "frpc"};
    char per[200] = {};
    for (unsigned k = 0; k < 4; k++) {
        unsigned v = 0, b = 0, pend = 0, smallest = ~0u;
        for (auto &r : l.remote) if (r.valid && r.rcid == chans[k]->rcid) {v++; b += r.busy; if (r.size < smallest) smallest = r.size;}
        for (auto &q : l.pending) if (q.data && q.rcid == chans[k]->rcid) pend++;
        const size_t used = strlen(per);
        snprintf(per + used, sizeof per - used, " %s(rcid %u): %u intents, %u busy, min %u, %u pending;", names[k], chans[k]->rcid, v, b,
                 v ? smallest : 0, pend);
    }
    IOLog("s9adsp: at %u s: intents by channel:%s\n", second, per);
    IOLog("s9adsp: at %u s: glink in %llu out %llu, IPCRTR %s, qrtr in %llu out %llu, apr_audio_svc %s, intents %u ours %u theirs, apr in %llu out %llu, core %s; channels%s\n",
          second, l.in, l.out, l.ipcrtr.openAcked ? "open" : "closed", l.qrtrIn, l.qrtrOut, l.apr.openAcked && l.apr.openRemote ? "open" : l.apr.openAcked || l.apr.openRemote ? "half open" : "closed",
          l.localCount, remote, l.aprIn, l.aprOut, l.aprReady == 1 ? "ready" : "not ready", l.channels[0] ? l.channels : " none");
}

// ---- A tone from the speakers (s9adsp=4): audio layer 3 ----
// As mainline plays to the S9's speaker link (sdm845.c, q6afe-dai.c, q6afe.c, q6routing.c, q6adm.c, q6asm.c, q6asm-dai.c), in its
// order: the quaternary MI2S bit clock (AFE clock set, 0x106 at 1.536 MHz), the port's I2S config (SD1, stereo, 16-bit, 48 kHz, WS
// internal: the amplifiers are clock consumers), the port started; the buffer mapped for ASM (pool 3), ASM session 1 opened for PCM
// writes, an ADM COPP on the port (NULL_COPP_TOPOLOGY) and the session routed to it; the media format; the amplifiers on; run; then
// the same 25 ms buffer written 120 times (3 s), four in flight. Then the amplifiers off and the port stopped.
constexpr uint32_t kAprSvcAfe = 4, kAprSvcAsm = 7, kAprSvcAdm = 8;
constexpr uint16_t kQuatMi2sRx = 0x1006, kQuatMi2sRxIndex = 22, kAsmPort = 1u << 8 | 1;   // session 1, stream 1
constexpr uint32_t kToneWrites = 120, kRingBytes = 0x10000;
struct Tone {
    unsigned step, waitTicks, ticks;
    uint32_t waitOp, status;
    bool waiting, got, finished, reported;
    uint64_t pa;
    uint32_t bytes, handle, sent, done, writeErrors, probes;
    uint16_t copp;
} gTone;

void put16(uint8_t *b, unsigned o, uint32_t v) {b[o] = (uint8_t)v; b[o + 1] = (uint8_t)(v >> 8);}
void put32(uint8_t *b, unsigned o, uint32_t v) {put16(b, o, v); put16(b, o + 2, v >> 16);}

void toneSend(Link &l, uint32_t svc, uint16_t sp, uint16_t dp, uint32_t op, uint32_t token, const uint8_t *b, uint32_t n, uint32_t wait) {
    gTone.waiting = true; gTone.got = false; gTone.waitOp = wait; gTone.waitTicks = 0; gTone.status = 0;
    aprSendTo(l, svc, sp, dp, op, token, b, n);
}

bool toneRx(Link &l, uint32_t opcode, const uint8_t *pl, uint32_t plen) {
    if (!gTone.step) return false;
    auto w = [&](uint32_t i) {return 4 * i + 4 <= plen ? le32(pl + 4 * i) : 0u;};
    if (opcode == 0x00010d99) {   // ASM_DATA_EVENT_WRITE_DONE_V2: address, handle, status
        if (w(3)) gTone.writeErrors++;
        if ((!gTone.done && gAdspLevel == 4) || (w(3) && gTone.writeErrors < 10)) IOLog("%s: tone: write done %u: status %#x\n", l.tag, gTone.done + 1, w(3));
        gTone.done++;
        return true;
    }
    if (!gTone.waiting) return false;
    if (opcode == kAprBasicRsp && w(0) == gTone.waitOp) {gTone.status = w(1); gTone.got = true; return true;}
    if (opcode == gTone.waitOp) {
        if (opcode == 0x00010d93) gTone.handle = w(0);                                  // ASM_CMDRSP_SHARED_MEM_MAP_REGIONS
        if (opcode == 0x00010329) {gTone.status = w(0); gTone.copp = (uint16_t)w(1);}   // ADM_CMDRSP_DEVICE_OPEN_V5
        gTone.got = true;
        return true;
    }
    return false;
}

const char *const kToneSteps[] = {"", "memory map", "asm open", "afe probe", "clock", "i2s config", "afe start", "adm open",
                                  "matrix map", "media format", "run", "playing", "afe stop", "asm close", "adm close", "clock off"};

// Sends step s's command
void toneIssue(Link &l, unsigned s) {
    uint8_t b[128] = {};
    switch (s) {
    case 3: { // AFE_PORT_CMD_DEVICE_STOP on the port, not started: does AFE answer at all? (any status will do)
        put16(b, 0, kQuatMi2sRx);
        toneSend(l, kAprSvcAfe, 0, 0, 0x000100e6, kQuatMi2sRxIndex, b, 4, 0x000100e6);
        break;
    }
    case 15:  // the same, off
    case 4:   // AFE_SVC_CMD_SET_PARAM: AFE_MODULE_CLOCK_SET / AFE_PARAM_ID_CLOCK_SET, afe_clk_set
        put32(b, 0, 12 + 20);
        put32(b, 16, 0x0001028f); put32(b, 20, 0x00010290); put16(b, 24, 20);
        put32(b, 28, 1); put32(b, 32, 0x106); put32(b, 36, 1536000); put16(b, 40, 1); put16(b, 42, 0); put32(b, 44, s != 15);
        toneSend(l, kAprSvcAfe, 0, 0, 0x000100f3, 1024, b, 48, 0x000100f3);
        break;
    case 13:  // ASM_STREAM_CMD_CLOSE
        toneSend(l, kAprSvcAsm, kAsmPort, kAsmPort, 0x00010bcd, 1, b, 0, 0x00010bcd);
        break;
    case 14:  // ADM_CMD_DEVICE_CLOSE_V5
        toneSend(l, kAprSvcAdm, kQuatMi2sRx, gTone.copp, 0x00010327, (uint32_t)kQuatMi2sRxIndex << 16, b, 0, 0x00010327);
        break;
    case 5:   // AFE_PORT_CMD_SET_PARAM_V2: AFE_MODULE_AUDIO_DEV_INTERFACE / AFE_PARAM_ID_I2S_CONFIG
        put16(b, 0, kQuatMi2sRx); put16(b, 2, 12 + 20);
        put32(b, 16, 0x0001020c); put32(b, 20, 0x0001020d); put16(b, 24, 20);
        put32(b, 28, 1); put16(b, 32, 16); put16(b, 34, 2 /* SD1 */); put16(b, 36, 1 /* stereo */); put16(b, 38, 1 /* WS internal */);
        put32(b, 40, 48000); put16(b, 44, 0); put16(b, 46, 0);
        toneSend(l, kAprSvcAfe, 0, 0, 0x000100ef, kQuatMi2sRxIndex, b, 48, 0x000100ef);
        break;
    case 6:   // AFE_PORT_CMD_DEVICE_START
        put16(b, 0, kQuatMi2sRx);
        toneSend(l, kAprSvcAfe, 0, 0, 0x000100e5, kQuatMi2sRxIndex, b, 4, 0x000100e5);
        break;
    case 1:   // ASM_CMD_SHARED_MEM_MAP_REGIONS: pool 3, one region of 8 KiB
        put16(b, 0, 3); put16(b, 2, 1); put32(b, 4, 0);
        put32(b, 8, (uint32_t)gTone.pa); put32(b, 12, (uint32_t)(gTone.pa >> 32)); put32(b, 16, gAdspLevel >= 5 ? kRingBytes : 8192);
        toneSend(l, kAprSvcAsm, 0, 0, 0x00010d92, 1u << 8, b, 20, 0x00010d93);
        break;
    case 2:   // ASM_STREAM_CMD_OPEN_WRITE_V3: legacy session, to the matrix, 16-bit, no POPP, multichannel PCM v2
        put32(b, 0, 0); put16(b, 4, 0); put16(b, 6, 16); put32(b, 8, 0x00010c68); put32(b, 12, 0x00010da5);
        toneSend(l, kAprSvcAsm, kAsmPort, kAsmPort, 0x00010db3, 1, b, 16, 0x00010db3);
        break;
    case 7:   // ADM_CMD_DEVICE_OPEN_V5: playback, on the port, NULL_COPP_TOPOLOGY, 2 channels FL FR, 16-bit, 48 kHz
        put16(b, 0, 0); put16(b, 2, 1); put16(b, 4, kQuatMi2sRx); put16(b, 6, 0); put32(b, 8, 0x00010312); put16(b, 12, 2);
        put16(b, 14, 16); put32(b, 16, 48000); b[20] = 1; b[21] = 2;
        toneSend(l, kAprSvcAdm, kQuatMi2sRx, kQuatMi2sRx, 0x00010326, (uint32_t)kQuatMi2sRxIndex << 16, b, 28, 0x00010329);
        break;
    case 8:   // ADM_CMD_MATRIX_MAP_ROUTINGS_V5: the RX matrix, session 1 to our COPP
        put32(b, 0, 0); put32(b, 4, 1); put16(b, 8, 1); put16(b, 10, 1); put16(b, 12, gTone.copp);
        toneSend(l, kAprSvcAdm, 0, 0, 0x00010325, 0, b, 16, 0x00010325);
        break;
    case 9:   // ASM_DATA_CMD_MEDIA_FMT_UPDATE_V2: 2 channels, 16-bit, 48 kHz, signed, FL FR
        put32(b, 0, 20); put16(b, 4, 2); put16(b, 6, 16); put32(b, 8, 48000); put16(b, 12, 1); b[16] = 1; b[17] = 2;
        toneSend(l, kAprSvcAsm, kAsmPort, kAsmPort, 0x00010d98, 1, b, 24, 0x00010d98);
        break;
    case 10:   // ASM_SESSION_CMD_RUN_V2, at once
        s9_amp_power(1);
        if (gAdspLevel == 4) s9_amp_report("on");
        toneSend(l, kAprSvcAsm, kAsmPort, kAsmPort, 0x00010daa, 1, b, 12, 0x00010daa);
        break;
    case 12:  // AFE_PORT_CMD_DEVICE_STOP
        put16(b, 0, kQuatMi2sRx);
        toneSend(l, kAprSvcAfe, 0, 0, 0x000100e6, kQuatMi2sRxIndex, b, 4, 0x000100e6);
        break;
    }
}

void toneWrite(Link &l) {
    uint8_t b[32] = {};
    put32(b, 0, (uint32_t)gTone.pa); put32(b, 4, (uint32_t)(gTone.pa >> 32)); put32(b, 8, gTone.handle); put32(b, 12, gTone.bytes);
    put32(b, 16, gTone.sent);
    aprSendTo(l, kAprSvcAsm, kAsmPort, kAsmPort, 0x00010dab, gTone.sent, b, 32);   // ASM_DATA_CMD_WRITE_V2
    gTone.sent++;
}

void toneFinish(Link &l, const char *why) {
    s9_amp_power(0);
    s9_amp_report("off");
    s9_audio_dma_report("after");
    IOLog("%s: diag: %u F3 messages (%u shown, %u over the cap), %u other packets\n", l.tag, gDiag.f3, gDiag.shown, gDiag.lost, gDiag.other);
    IOLog("%s: tone: %s; %u writes sent, %u done, %u with errors\n", l.tag, why, gTone.sent, gTone.done, gTone.writeErrors);
    gTone.finished = true;
}

// Called every 10 ms once the core is ready
void toneStep(Link &l) {
    Tone &t = gTone;
    if (t.finished) return;   // after the tone, no more SLIMbus polling (it ran every 10 ms for the rest of the boot)
    ngdPoll(l);
    // tone22: s9adsppace=<s> waits that long before each next step and logs it first, so a reset is pinned to one step in
    // the USB log (tone20 and tone21 reset within a second of the first command, now that every command is answered)
    static unsigned paceLeft, paceNext;
    if (paceNext) {
        if (--paceLeft) return;
        const unsigned s = paceNext;
        paceNext = 0;
        IOLog("%s: tone: next: %s\n", l.tag, kToneSteps[s]);
        t.step = s;
        if (s == 11) {t.ticks = 0; return;}
        toneIssue(l, s);
        return;
    }
    auto advance = [&](unsigned s) {
        unsigned pace = 0;
        PE_parse_boot_argn("s9adsppace", &pace, sizeof pace);
        if (pace) {paceNext = s; paceLeft = pace * 100; return;}
        t.step = s;
        if (s == 11) {t.ticks = 0; return;}
        toneIssue(l, s);
    };
    if (!t.step) {
        ++t.ticks;
        if (t.ticks == 1) {
            if (gQmi.pdrPort) pdrStart(l); else IOLog("%s: pdr: no servreg notifier announced\n", l.tag);
            if (gQmi.slimPort) slimStart(l); else IOLog("%s: slimbus: no service 769 announced\n", l.tag);
        }
        const bool slimDone = !gQmi.slimStep || gQmi.slimStep >= 3, pdrDone = !gQmi.pdrStep || gQmi.pdrStep >= 2;
        if (t.ticks < 100 || (!(slimDone && pdrDone) && t.ticks < 400)) return;   // a second after the versions, up to 4 s for QMI
        // tone12: s9adspwait=<s> holds the first AFE/ASM command back that long after the bring-up (Linux sent its first at
        // playback, minutes after boot; ours went out within seconds, which might wedge an AFE still starting)
        static bool prepared;
        static unsigned waitTicks;
        if (prepared) {
            if (--waitTicks) return;
            IOLog("%s: tone: the wait is over; starting\n", l.tag);
            diagMask(l);
            advance(1);
            return;
        }
        IOLog("%s: tone: slimbus step %u, pdr step %u (audio_pd %#x)\n", l.tag, gQmi.slimStep, gQmi.pdrStep, gQmi.pdState);
        if (gQmi.slimStep == 3) ngdSatellite(l);
        aprSend(l, kAprSvcCore, 0x0001292c, 200, nullptr, 0);   // AVCS_CMD_GET_FWK_VERSION: each service's API version (q6core.c)
        const int amps = s9_amp_prepare();
        t.pa = s9_audio_dma(&t.bytes);
        IOLog("%s: tone: %d amplifiers ready, buffer %#llx (%u bytes a write)\n", l.tag, amps, t.pa, t.bytes);
        if (!amps || !t.pa) {t.finished = true; return;}
        s9_audio_dma_report("before");
        unsigned wait = 0;
        PE_parse_boot_argn("s9adspwait", &wait, sizeof wait);
        if (wait) {
            prepared = true;
            waitTicks = wait * 100;
            IOLog("%s: tone: waiting %u s before the first audio command\n", l.tag, wait);
            return;
        }
        diagMask(l);
        t.step = 1;
        toneIssue(l, 1);
        return;
    }
    if (t.step == 11) {   // playing
        t.ticks++;
        while (t.sent < kToneWrites && t.sent - t.done < 4) toneWrite(l);
        if (t.done >= 40 && !t.reported) {t.reported = true; s9_amp_report("playing"); s9_audio_dma_report("playing");}
        if (t.done >= kToneWrites || t.ticks > 600) {
            IOLog("%s: tone: %s after %u writes done\n", l.tag, t.done >= kToneWrites ? "played" : "stalled", t.done);
            s9_amp_power(0);
            t.step = 12;
            toneIssue(l, 12);
        }
        return;
    }
    if (!t.waiting) return;
    if (!t.got) {
        // tone4: the AFE probe is sent again every 3 s for 5 minutes: does AFE come up late?
        if (t.step == 3 && t.waitTicks + 1 > 300 && t.probes < 12) {
            if (!(t.probes % 10)) IOLog("%s: tone: afe probe %u unanswered\n", l.tag, t.probes + 1);
            t.probes++;
            toneIssue(l, t.step);
            return;
        }
        if (++t.waitTicks > 200 && (t.step != 3 || t.probes >= 12)) {
            IOLog("%s: tone: no answer to %s (%#x) in 2 s\n", l.tag, kToneSteps[t.step], t.waitOp);
            // tone2: the first five steps go on regardless (a late answer is still logged), to see which services answer
            if (t.step <= 6) {t.waiting = false; toneIssue(l, ++t.step);}
            else toneFinish(l, "stopped");
        }
        return;
    }
    t.waiting = false;
    if (t.step == 3) IOLog("%s: tone: afe answered probe %u (%u s after the first)\n", l.tag, t.probes + 1, t.probes * 3);
    IOLog("%s: tone: %s: status %#x%s\n", l.tag, kToneSteps[t.step], t.status,
          t.step == 1 ? " (map handle follows)" : t.step == 7 ? " (copp follows)" : "");
    if (t.step == 1) IOLog("%s: tone: map handle %#x\n", l.tag, t.handle);
    if (t.step == 7) IOLog("%s: tone: copp %#x\n", l.tag, t.copp);
    if (t.status && t.step != 3) {toneFinish(l, "stopped"); return;}
    if (t.step == 12) {toneFinish(l, "done"); return;}
    advance(t.step + 1);
}

// ---- Playback (s9adsp=5): audio layer 4 ----
// The tone's path, kept ready and used on demand. Producers (debug.s9pcm, debug.s9beep) fill periods of 10 ms in a 64 KiB ring that the ADSP reads
// directly; once three are there the clock, the port, the session and the amplifiers are brought up, and 1.5 s after the last one everything is
// closed again, so the amplifiers and the port are off whenever nothing plays. The ADSP is given up to 6 periods at a time (60 ms).
constexpr uint32_t kPeriodFrames = 480, kPeriodBytes = kPeriodFrames * 4, kPeriods = 32, kAhead = 6, kCopyBytes = 4 * kPeriodBytes;
struct Play {
    IOLock *lock;
    uint8_t *copy;                       // what comes from user space, under the lock (allocated: the kernel's __DATA is full)
    int16_t *ring;                       // null until the ADSP is ready for sound
    uint32_t wr, partial;                // periods filled since the start; bytes in the one being filled
    uint32_t rd;                         // periods given to the ADSP
    uint32_t dropped, starts, idle, beepFrames, beepAt, underruns;
    uint32_t quiet;                      // bytes of silence in a row
    bool failed;
} gPlay;
const int16_t kBeep[48] = {0, 1069, 2120, 3135, 4096, 4987, 5793, 6499, 7094, 7568, 7913, 8122, 8192, 8122, 7913, 7568, 7094, 6499, 5793, 4987, 4096, 3135,
                           2120, 1069, 0, -1069, -2120, -3135, -4096, -4987, -5793, -6499, -7094, -7568, -7913, -8122, -8192, -8122, -7913, -7568, -7094,
                           -6499, -5793, -4987, -4096, -3135, -2120, -1069};

// Periods the producers may fill: those the ADSP isn't done with stay theirs. With the lock held.
uint32_t playRoom() {
    const uint32_t unread = gPlay.wr - (gPlay.rd - (gTone.sent - gTone.done));
    return unread < kPeriods - 1 ? kPeriods - 1 - unread : 0;
}
void playClean(const void *at, uint32_t bytes) {
    for (uintptr_t a = (uintptr_t)at & ~63ul; a < (uintptr_t)at + bytes; a += 64) __asm__ volatile("dc cvac, %0" :: "r"(a) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}
// Whole frames into the ring; what doesn't fit is dropped. The bytes taken. With the lock held. After 5 s of nothing but zeros the zeros stop here, so the ring
// runs dry and the ADSP's path and the amplifiers close: iOS keeps some silent sounds going for good (1106, the charger's chime, waits for a vibration that
// never ends: no motor yet). The first frame that isn't zero opens them again.
uint32_t playPut(const uint8_t *from, uint32_t bytes) {
    uint32_t taken = 0;
    bool silent = true;
    for (uint32_t i = 0; silent && i < bytes; i++) silent = !from[i];
    if (!silent) gPlay.quiet = 0;
    else if (gPlay.quiet >= 5 * 48000 * 4) return bytes;
    else gPlay.quiet += bytes;
    while (taken < bytes) {
        if (!playRoom()) {gPlay.dropped += (bytes - taken) / 4; break;}
        const uint32_t n = min(bytes - taken, kPeriodBytes - gPlay.partial);
        uint8_t *period = (uint8_t *)gPlay.ring + (gPlay.wr % kPeriods) * kPeriodBytes;
        memcpy(period + gPlay.partial, from + taken, n);
        taken += n;
        if ((gPlay.partial += n) == kPeriodBytes) {playClean(period, kPeriodBytes); gPlay.partial = 0; gPlay.wr++;}
    }
    return taken;
}
// debug.s9beep: 1 kHz at -12 dBFS, 400 ms with 10 ms ramps, then 200 ms of silence, over and over. With the lock held.
void playBeep() {
    int16_t s[2 * kPeriodFrames];
    while (gPlay.beepFrames >= kPeriodFrames && playRoom() > kPeriods / 2) {
        for (uint32_t f = 0; f < kPeriodFrames; f++, gPlay.beepAt++) {
            const uint32_t at = gPlay.beepAt % 28800;
            const int32_t gain = at >= 19200 ? 0 : at < 480 ? (int32_t)at : at >= 18720 ? (int32_t)(19200 - at) : 480;
            s[2 * f] = s[2 * f + 1] = (int16_t)(kBeep[at % 48] * gain / 480);
        }
        gPlay.beepFrames -= kPeriodFrames;
        playPut((const uint8_t *)s, sizeof s);
    }
}
void playStop(Link &l, const char *why) {
    IOLog("%s: play: %s: %u periods given, %u done, %u errors, %u frames dropped, %u times empty\n", l.tag, why, gTone.sent, gTone.done, gTone.writeErrors,
          gPlay.dropped, gPlay.underruns);
    gPlay.failed = true;
    s9_amp_power(0);
    IOLockLock(gPlay.lock);
    gPlay.ring = nullptr;
    IOLockUnlock(gPlay.lock);
}

// Every 10 ms. t.step: 0 until the ADSP is ready, 1 the ring mapped, 20 idle, else toneIssue's
void playStep(Link &l) {
    Tone &t = gTone;
    if (gPlay.failed) return;
    if (!t.step) {
        ++t.ticks;
        if (t.ticks == 1) {
            if (gQmi.pdrPort) pdrStart(l);
            if (gQmi.slimPort) slimStart(l);
        }
        const bool slimDone = !gQmi.slimStep || gQmi.slimStep >= 3, pdrDone = !gQmi.pdrStep || gQmi.pdrStep >= 2;
        ngdPoll(l);
        if (t.ticks < 100 || (!(slimDone && pdrDone) && t.ticks < 400)) return;
        if (gQmi.slimStep == 3) ngdSatellite(l);
        const int amps = s9_amp_prepare();
        t.pa = s9_audio_dma(&t.bytes);
        uint32_t size = 0;
        int16_t *ring = s9_audio_buffer(&size);
        if (!amps || !t.pa || !ring || size < kRingBytes) {IOLog("%s: play: %d amplifiers, buffer %#llx: no sound\n", l.tag, amps, t.pa); gPlay.failed = true; return;}
        bzero(ring, kRingBytes);
        playClean(ring, kRingBytes);
        t.step = 1;
        toneIssue(l, 1);
        return;
    }
    if (t.step == 20) {   // idle
        IOLockLock(gPlay.lock);
        playBeep();
        const uint32_t ready = gPlay.wr - gPlay.rd;
        IOLockUnlock(gPlay.lock);
        if (ready < 3) return;
        t.sent = t.done = t.writeErrors = 0;
        gPlay.idle = gPlay.underruns = 0;
        gPlay.starts++;
        t.step = 2;
        toneIssue(l, 2);
        return;
    }
    if (t.step == 11) {   // playing
        IOLockLock(gPlay.lock);
        playBeep();
        uint32_t ready = gPlay.wr - gPlay.rd;
        while (ready && t.sent - t.done < kAhead) {
            uint8_t b[32] = {};
            const uint64_t at = t.pa + (gPlay.rd % kPeriods) * kPeriodBytes;
            put32(b, 0, (uint32_t)at); put32(b, 4, (uint32_t)(at >> 32)); put32(b, 8, t.handle); put32(b, 12, kPeriodBytes); put32(b, 16, t.sent);
            aprSendTo(l, kAprSvcAsm, kAsmPort, kAsmPort, 0x00010dab, t.sent, b, 32);
            t.sent++; gPlay.rd++; ready--;
        }
        IOLockUnlock(gPlay.lock);
        if (t.sent == t.done) {
            if (!gPlay.idle++) gPlay.underruns++;
        } else {
            static uint32_t lastDone, stuck;
            if (lastDone != t.done) {lastDone = t.done; stuck = 0;}
            else if (++stuck > 300) {stuck = 0; playStop(l, "the ADSP stopped taking sound"); return;}
            gPlay.idle = 0;
        }
        if (gPlay.idle > 150) {
            s9_amp_power(0);
            t.step = 13;
            toneIssue(l, 13);
        }
        return;
    }
    if (!t.waiting) return;
    if (!t.got) {
        if (++t.waitTicks > 200) {IOLog("%s: play: no answer to %s\n", l.tag, kToneSteps[t.step]); playStop(l, "off for this start");}
        return;
    }
    t.waiting = false;
    if (t.status) {IOLog("%s: play: %s: status %#x\n", l.tag, kToneSteps[t.step], t.status); if (t.step < 12) {playStop(l, "off for this start"); return;}}
    // map, idle | open, clock, port config, port start, ADM, matrix, format, run, playing | ASM close, ADM close, port stop, clock off, idle
    static const uint8_t kNext[16] = {0, 20, 4, 0, 5, 6, 7, 8, 9, 10, 11, 0, 15, 14, 12, 20};
    const unsigned from = t.step;
    t.step = kNext[from];
    if (t.step == 20) {
        if (from == 1) {
            uint32_t size = 0;
            IOLockLock(gPlay.lock);
            gPlay.ring = s9_audio_buffer(&size);
            IOLockUnlock(gPlay.lock);
            IOLog("%s: play: ready (map handle %#x)\n", l.tag, t.handle);
        } else {
            if (gPlay.starts <= 20) IOLog("%s: play: stopped: %u periods, %u errors, %u frames dropped, %u times empty\n", l.tag, t.done, t.writeErrors,
                                          gPlay.dropped, gPlay.underruns);
            if (gPlay.starts == 1) s9_audio_dma_report("after");
        }
        return;
    }
    if (t.step == 11) {if (gPlay.starts <= 20) IOLog("%s: play: started\n", l.tag); if (gPlay.starts == 1) s9_amp_report("on"); return;}
    toneIssue(l, t.step);
}

// ---- The main microphone (s9adsp=5): off until something records ----
// A digital one behind the WCD9340 (Lineage's "main-mic": DMIC0 on MIC BIAS1 -> decimator 7 -> SLIMbus TX port 7, channel 135), read by the ADSP's AFE as SLIMBUS_0_TX and
// handed over by ASM session 2 in 20 ms buffers, 48 kHz, 16-bit, one channel. Registers and order as mainline (drivers/mfd/wcd934x.c, sound/soc/codecs/wcd934x.c, q6afe.c,
// q6adm.c, q6asm.c, slimbus/stream.c and qcom-ngd-ctrl.c). iOS's way in is S9Audio's methods 2 and 3 (s9_mic_read, s9_mic_listen): the samples wait in gMicOut, at most a third
// of a second of them, and it goes off when told to, when the client closes, or by itself once nobody has read for half a second. debug.s9mic=<1-5 s> is a test: it only logs how
// loud it was. Every buffer is wiped once taken.
constexpr uint16_t kSlim0Tx = 0x4001, kMicSession = 2u << 8 | 1;
constexpr uint32_t kMicToken = 0x4d000000, kMicRead = 0x4d800000, kMicBytes = 1920, kMicBuffers = 32, kMicAhead = 8;
constexpr uint8_t kMicPort = 7, kMicChannel = 128 + 7;
struct Mic {
    unsigned step, waitTicks, ticks;
    uint32_t want, status, handle, bufferTicks;
    uint16_t copp;
    bool waiting, got, up, mapped, failed, afe, adm, asmOpen, slim, codec;
    uint32_t sent, done, errors, seconds;
    uint64_t sum, samples, nonzero, bytes;
    uint32_t peak;
    bool live;                 // for iOS, until it stops; else the test's seconds
    unsigned op;               // of micCodecOps
} gMic;
volatile uint32_t gMicAsked;   // seconds, from debug.s9mic
int gMicGain = 20;             // dB, the decimator's volume (Android's 1-7 dB, and more after it in the ADSP, which we don't have)
constexpr uint32_t kMicRing = 16384, kMicLead = 2880;   // frames: a third of a second; 60 ms kept in hand
struct MicOut {
    IOLock *lock;
    int16_t *ring;
    uint32_t wr, rd, idle;     // frames since the start; ticks since the last read
    bool wanted, flowing;
} gMicOut;
const char *const kMicSteps[] = {"", "codec", "memory map", "slimbus config", "afe start", "adm open", "asm open", "matrix map", "format", "run", "bus channel", "recording",
                                 "asm close", "adm close", "afe stop", "codec off"};
int16_t *micBuffer(uint32_t n) {
    uint32_t size = 0;
    int16_t *all = s9_audio_buffer(&size);
    return all && size >= kRingBytes + kMicBuffers * kMicBytes ? all + (kRingBytes + (n % kMicBuffers) * kMicBytes) / 2 : nullptr;
}
// Written back and dropped from the caches: before the ADSP writes it and again before it is read
void micFlush(const void *at, uint32_t bytes) {
    for (uintptr_t a = (uintptr_t)at & ~63ul; a < (uintptr_t)at + bytes; a += 64) __asm__ volatile("dc civac, %0" :: "r"(a) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}
// The codec's switch-on, a few registers a tick so that playback is not kept waiting. First its supplies, once a start (wcd934x_bring_up, the 9.6 MHz clock, the DMICs out of
// reset, MIC BIAS1 at 1.8 V as in Lineage's device tree); then wcd934x_enable_ana_bias_and_sysclk; the route; the bias; the microphone's 2.4 MHz clock; the decimator at 48 kHz.
struct MicOp {uint16_t reg; uint8_t mask, value; uint16_t us;};
constexpr unsigned kMicUpOps = 11;
const MicOp kMicOps[] = {{0x0009, 0xff, 0x01, 0}, {0x071b, 0xff, 0x19, 0}, {0x071c, 0xff, 0x15, 1100}, {0x0011, 0xff, 0x05, 0}, {0x0011, 0xff, 0x07, 0}, {0x0009, 0xff, 0x03, 0},
    {0x0009, 0xff, 0x07, 0}, {0x0011, 0xff, 0x03, 0}, {0x0003, 0x03, 0x01, 0}, {0x021b, 0x80, 0x00, 0}, {0x0622, 0x3f, (1800 - 1000) / 50, 0},
    {0x0601, 0x80, 0x80, 0}, {0x0601, 0x40, 0x40, 1100}, {0x0601, 0x40, 0, 0}, {0x0601, 0x20, 0, 0}, {0x0711, 0x80, 0x80, 0}, {0x0711, 0x30, 0x10, 0}, {0x0711, 0x02, 0, 0},
    {0x0711, 0x01, 0x01, 0}, {0x0d42, 0x01, 0x01, 0}, {0x0d41, 0x01, 0x01, 0}, {0x0002, 0x03, 0, 20}, {0x0603, 0x80, 0x80, 110},
    {0x0d25, 0x0c, 0, 0}, {0x0d29, 0x38, 1u << 3, 0}, {0x0d3b, 0xc0, 2u << 6, 0}, {0x0622, 0xc0, 0x40, 0}, {0x0218, 0x0e, 2u << 1, 0}, {0x0218, 0x01, 0x01, 0},
    {0x0aa1, 0x1f, 0x04, 0}, {0x0aa1, 0x20, 0x20, 0}};
constexpr unsigned kMicOpCount = sizeof kMicOps / sizeof *kMicOps;
// 1 more to do, 0 done, -1 failed
int micCodecOn() {
    Mic &m = gMic;
    for (unsigned n = 0; n < 6 && m.op < kMicOpCount; n++, m.op++) {
        const MicOp &o = kMicOps[m.op];
        if (o.mask == 0xff ? codecWrite(o.reg, o.value) : codecUpdate(o.reg, o.mask, o.value)) return -1;
        if (o.us) IODelay(o.us);
    }
    if (m.op < kMicOpCount) return 1;
    m.up = true;
    int e = codecWrite(0x0aa4, (uint8_t)(int8_t)gMicGain);   // taken only once the decimator runs
    // the port in the interface device: channel mask, then 12-byte water mark and on
    e |= slimValue(true, gCodecIfc, 0x800, 0);
    e |= slimValue(true, gCodecIfc, 0x800 + 0x100 + 4 * kMicPort, 1u << kMicPort); e |= slimValue(true, gCodecIfc, 0x800 + 0x101 + 4 * kMicPort, 0);
    e |= slimValue(true, gCodecIfc, 0x800 + 0x50 + kMicPort, 5);
    return e ? -1 : 0;
}
// Everything micCodecOn switched on. True once the microphone's bias, clock and decimator read back as off.
bool micCodecOff() {
    slimValue(true, gCodecIfc, 0x800 + 0x50 + kMicPort, 0);
    codecUpdate(0x0aa1, 0x20, 0);
    codecUpdate(0x0218, 0x01, 0);
    codecUpdate(0x0622, 0xc0, 0);
    codecUpdate(0x0d3b, 0xc0, 0); codecUpdate(0x0d29, 0x38, 0);
    const int bias = codecRead(0x0622), clock = codecRead(0x0218), path = codecRead(0x0aa1);
    codecUpdate(0x0711, 0x81, 0); codecUpdate(0x0601, 0x80, 0); codecUpdate(0x0601, 0x40, 0);
    return bias >= 0 && !(bias & 0xc0) && clock >= 0 && !(clock & 1) && path >= 0 && !(path & 0x20);
}
// The codec's port as the source of a 48 kHz, 16-bit channel (12 x 4000: isochronous, coefficient 3, exponent 2), defined and activated by the manager
int micBusOn() {
    uint8_t connect[4] = {(uint8_t)gCodec, kMicPort, kMicChannel, 0};
    uint8_t define[6] = {(uint8_t)gCodec, 16 >> 2 | 1u << 5, 2u << 4, 3 | 1u << 7, 0, kMicChannel};
    uint8_t now[2] = {0, (uint8_t)gCodec};
    int e = slimManager(0x2c, connect, 4, 3);
    if (!e) {gMic.slim = true; e = slimManager(0x21, define, 6, 4);}
    return e ? e : slimManager(0x24, now, 2, 0);
}
void micSend(Link &l, uint32_t svc, uint16_t sp, uint16_t dp, uint32_t op, const uint8_t *b, uint32_t n, uint32_t want) {
    gMic.waiting = true; gMic.got = false; gMic.want = want; gMic.waitTicks = 0; gMic.status = 0;
    aprSendTo(l, svc, sp, dp, op, kMicToken | gMic.step, b, n);
}
bool micRx(uint32_t opcode, uint32_t token, const uint8_t *pl, uint32_t plen) {
    auto w = [&](uint32_t i) {return 4 * i + 4 <= plen ? le32(pl + 4 * i) : 0u;};
    if ((token & 0xff800000) == kMicRead) {
        if (opcode == 0x00010d9a) {   // ASM_DATA_EVENT_READ_DONE_V2: status, address (2), handle, bytes, offset
            const uint32_t n = gMic.done++, bytes = min(w(4), kMicBytes);
            int16_t *s = micBuffer(n);
            if (w(0) || (token & 0x7fffff) != (n & 0x7fffff) || !s) {gMic.errors++; return true;}
            micFlush(s, kMicBytes);
            if (n >= 10) for (uint32_t i = 0; i < bytes / 2; i++) {   // the first 200 ms settle
                const uint32_t a = (uint32_t)(s[i] < 0 ? -(int32_t)s[i] : s[i]);
                gMic.sum += a; gMic.samples++; gMic.nonzero += a != 0;
                if (a > gMic.peak) gMic.peak = a;
            }
            gMic.bytes += bytes;
            if (gMic.live && n >= 2) {
                IOLockLock(gMicOut.lock);
                for (uint32_t i = 0; i < bytes / 2; i++) gMicOut.ring[gMicOut.wr++ % kMicRing] = s[i];
                if (gMicOut.wr - gMicOut.rd > kMicRing / 2) gMicOut.rd = gMicOut.wr - kMicLead;   // the reader is late: skip to now
                IOLockUnlock(gMicOut.lock);
            }
            bzero(s, kMicBytes);
            micFlush(s, kMicBytes);
        } else if (opcode == kAprBasicRsp && w(1)) {if (!gMic.errors++) IOLog("s9mic: a read was refused: %#x\n", w(1));}
        return true;
    }
    if ((token & 0xffffff00) != kMicToken) return false;
    if (!gMic.waiting || (token & 0xff) != gMic.step) return true;   // late
    if (opcode == kAprBasicRsp && (w(0) == gMic.want || w(1))) {gMic.status = w(1); gMic.got = true;}
    else if (opcode == gMic.want) {
        if (opcode == 0x00010d93) gMic.handle = w(0);
        if (opcode == 0x00010329) {gMic.status = w(0); gMic.copp = (uint16_t)w(1);}
        gMic.got = true;
    }
    return true;
}
void micRead(Link &l) {
    uint8_t b[20] = {};
    const uint64_t at = gTone.pa + kRingBytes + (gMic.sent % kMicBuffers) * kMicBytes;
    put32(b, 0, (uint32_t)at); put32(b, 4, (uint32_t)(at >> 32)); put32(b, 8, gMic.handle); put32(b, 12, kMicBytes); put32(b, 16, gMic.sent);
    aprSendTo(l, kAprSvcAsm, kMicSession, kMicSession, 0x00010dac, kMicRead | (gMic.sent & 0x7fffff), b, 20);   // ASM_DATA_CMD_READ_V2
    gMic.sent++;
}
// Sends step s's command, or does it if it is ours alone. False: it failed there and then.
bool micIssue(Link &l, unsigned s) {
    Mic &m = gMic;
    uint8_t b[64] = {};
    m.step = s; m.waiting = false;
    switch (s) {
    case 1: m.codec = true; m.op = m.up ? kMicUpOps : 0; return true;   // the rest in micStep
    case 2: {
        if (m.mapped) return true;
        const uint64_t at = gTone.pa + kRingBytes;
        put16(b, 0, 3); put16(b, 2, 1); put32(b, 8, (uint32_t)at); put32(b, 12, (uint32_t)(at >> 32)); put32(b, 16, kRingBytes);
        micSend(l, kAprSvcAsm, 0, 0, 0x00010d92, b, 20, 0x00010d93);
        return true;
    }
    case 3:   // AFE_PARAM_ID_SLIMBUS_CONFIG: version 1, device 1 (0), 16 bits, no format, one channel, its number, 48 kHz
        put16(b, 0, kSlim0Tx); put16(b, 2, 12 + 24);
        put32(b, 16, 0x0001020c); put32(b, 20, 0x00010212); put16(b, 24, 24);
        put32(b, 28, 1); put16(b, 34, 16); put16(b, 38, 1); b[40] = kMicChannel; put32(b, 48, 48000);
        micSend(l, kAprSvcAfe, 0, 0, 0x000100ef, b, 52, 0x000100ef);
        return true;
    case 4: put16(b, 0, kSlim0Tx); m.afe = true; micSend(l, kAprSvcAfe, 0, 0, 0x000100e5, b, 4, 0x000100e5); return true;
    case 5:   // recording (2), one channel, front centre
        put16(b, 2, 2); put16(b, 4, kSlim0Tx); put32(b, 8, 0x00010312); put16(b, 12, 1); put16(b, 14, 16); put32(b, 16, 48000); b[20] = 3;
        micSend(l, kAprSvcAdm, kSlim0Tx, kSlim0Tx, 0x00010326, b, 28, 0x00010329);
        return true;
    case 6:   // ASM_STREAM_CMD_OPEN_READ_V3
        put32(b, 8, 0x00010c68); put32(b, 12, 0x00010da5); put16(b, 16, 16);
        micSend(l, kAprSvcAsm, kMicSession, kMicSession, 0x00010db4, b, 20, 0x00010db4);
        return true;
    case 7:   // the TX matrix: session 2 from our COPP
        put32(b, 0, 1); put32(b, 4, 1); put16(b, 8, 2); put16(b, 10, 1); put16(b, 12, m.copp);
        micSend(l, kAprSvcAdm, 0, 0, 0x00010325, b, 16, 0x00010325);
        return true;
    case 8:   // ASM_STREAM_CMD_SET_ENCDEC_PARAM, ASM_PARAM_ID_ENCDEC_ENC_CFG_BLK_V2
        put32(b, 0, 0x00010da3); put32(b, 4, 28); put32(b, 12, 20); put16(b, 16, 1); put16(b, 18, 16); put32(b, 20, 48000); put16(b, 24, 1); b[28] = 3;
        micSend(l, kAprSvcAsm, kMicSession, kMicSession, 0x00010c10, b, 36, 0x00010c10);
        return true;
    case 9:
        while (m.sent < kMicAhead) micRead(l);
        micSend(l, kAprSvcAsm, kMicSession, kMicSession, 0x00010daa, b, 12, 0x00010daa);
        return true;
    case 10: {
        const int e = micBusOn();
        if (e) IOLog("s9mic: bus channel: %d\n", e);
        return !e;
    }
    case 11: m.ticks = 0; return true;
    case 12:
        if (m.slim) {uint8_t cut[3] = {(uint8_t)gCodec, kMicPort, 0}; const int e = slimManager(0x2e, cut, 3, 2); if (e) IOLog("s9mic: port disconnect: %d\n", e); m.slim = false;}
        if (m.asmOpen) micSend(l, kAprSvcAsm, kMicSession, kMicSession, 0x00010bcd, b, 0, 0x00010bcd);
        return true;
    case 13: if (m.adm) micSend(l, kAprSvcAdm, kSlim0Tx, m.copp, 0x00010327, b, 0, 0x00010327); return true;
    case 14: put16(b, 0, kSlim0Tx); if (m.afe) micSend(l, kAprSvcAfe, 0, 0, 0x000100e6, b, 4, 0x000100e6); return true;
    case 15: return !m.codec || micCodecOff();
    }
    return true;
}
// Every 10 ms, after playStep. Any failure goes to step 12, which closes whatever is open; the codec's part is always switched off at the end.
void micStep(Link &l) {
    Mic &m = gMic;
    if (!m.step) {
        const uint32_t seconds = gMicAsked;
        const bool live = gMicOut.wanted;
        if ((!seconds && !live) || !gMicOut.ring || gPlay.failed || gTone.step < 11 || !gTone.pa) return;   // the ADSP isn't ready for sound yet
        gMicAsked = 0;
        if (!gCodec || !gCodecIfc || !micBuffer(0)) {IOLog("s9mic: no codec or no buffer\n"); return;}
        m.live = live; m.seconds = live ? 1 : seconds; m.sent = m.done = m.errors = m.peak = 0; m.sum = m.samples = m.nonzero = m.bytes = 0;
        m.failed = m.afe = m.adm = m.asmOpen = m.slim = m.codec = false;
        bzero(micBuffer(0), kMicBuffers * kMicBytes);
        micFlush(micBuffer(0), kMicBuffers * kMicBytes);
        static unsigned starts;
        if (++starts <= 50) {if (live) IOLog("s9mic: on for iOS\n"); else IOLog("s9mic: on for %u s\n", seconds);}
        micIssue(l, 1);
        return;
    }
    if (m.live) {   // half a second without a read, or told to stop: wanted goes, and with it the recording
        IOLockLock(gMicOut.lock);
        if (++gMicOut.idle > 50) gMicOut.wanted = false;
        IOLockUnlock(gMicOut.lock);
    }
    if (m.step == 1) {
        const int e = micCodecOn();
        if (e > 0) return;
        if (e) {IOLog("s9mic: codec: failed at register %#x\n", m.op < kMicOpCount ? kMicOps[m.op].reg : 0xaa4); m.failed = true; m.up = false; m.step = 11; m.seconds = 0;}
    }
    if (m.waiting) {
        if (!m.got && ++m.waitTicks <= 200) return;
        const bool ok = m.got && !m.status;
        m.waiting = false;
        if (!ok) {
            IOLog("s9mic: %s: %s %#x\n", kMicSteps[m.step], m.got ? "status" : "no answer", m.status);
            m.failed = true;
            if (m.step < 12) {m.step = 11; m.seconds = 0;}
        }
        if (ok && m.step == 2) m.mapped = true;
        if (ok && m.step == 5) m.adm = true;
        if (ok && m.step == 6) m.asmOpen = true;
    }
    if (m.step == 11 && m.seconds) {
        while (m.sent - m.done < kMicAhead) micRead(l);
        if (m.live ? gMicOut.wanted : ++m.ticks < m.seconds * 100) return;
    }
    if (m.step == 15) {
        bzero(micBuffer(0), kMicBuffers * kMicBytes);
        micFlush(micBuffer(0), kMicBuffers * kMicBytes);
        IOLockLock(gMicOut.lock);
        bzero(gMicOut.ring, kMicRing * 2);
        gMicOut.wr = gMicOut.rd = 0;
        gMicOut.flowing = false;
        if (m.failed) gMicOut.wanted = false;   // iOS may ask again; it is not tried over and over here
        IOLockUnlock(gMicOut.lock);
        static unsigned stops;
        if (++stops <= 50 || m.failed) IOLog("s9mic: off%s; %u buffers (%llu bytes), %u errors; loudest %u, mean %llu, %llu %% of %llu samples not zero\n", m.failed ? " after a failure" : "", m.done, m.bytes,
              m.errors, m.peak, m.samples ? m.sum / m.samples : 0, m.samples ? m.nonzero * 100 / m.samples : 0, m.samples);
        m.step = 0;
        return;
    }
    const unsigned next = m.step + 1;
    if (!micIssue(l, next)) {
        IOLog("s9mic: %s: failed\n", kMicSteps[next]);
        m.failed = true;
        if (next < 12) {m.step = 11; m.seconds = 0;}
    }
}

void adspLinkRun() {
    Link &l = gAdspLink;
    l.host = kHostAdsp; l.kickBit = 8; l.tag = "s9adsp"; l.peer = "the ADSP"; l.adsp = true;
    if (!mapWindow(l.smem, kSmemBase, kSmemSize) || !mapWindow(l.ipc, kApcsPage, 0x1000) || !mapWindow(l.mutex, kTcsrMutexSmem, 0x1000)) {
        IOLog("s9adsp: glink: maps failed\n");
        return;
    }
    l.kick = reinterpret_cast<volatile uint32_t *>(l.ipc.va + 0xc);
    if (!findPartition(l)) {IOLog("s9adsp: glink: no adsp partition\n"); return;}
    uint32_t size = 0;
    for (unsigned i = 0; i < 100 && !(findItem(l, 478, &l.desc, &size) && size == 32 && findItem(l, 480, &l.rx, &l.rxBytes)); i++) IOSleep(100);
    if (!l.desc || !l.rx || l.rxBytes < 1024) {IOLog("s9adsp: glink: the ADSP's descriptor or FIFO never appeared\n"); return;}
    const int64_t fifo = smemAlloc(l, 479, kFifoBytes);
    if (fifo < 0) {IOLog("s9adsp: glink: FIFO allocation: %lld\n", fifo); return;}
    l.tx = (uint32_t)fifo;
    // adsp5: our SMP2P item for the ADSP, as mainline's smp2p probe makes it (sdm845.dtsi smp2p-lpass: items 443 in, 429 out, local
    // pid 0, remote pid 2, kicked through APCS IPC bit 10; one entry, "master-kernel"). adsp4 found the ADSP's own item with no
    // entries: it publishes its ready bits only once it sees ours.
    const int64_t out = smemAlloc(l, 429, 20 + 20 * 16);
    if (out >= 0) {
        const uint32_t o = (uint32_t)out;
        l.w(o) = 0x504d5324;                    // '$SMP'
        l.w(o + 4) = 1u << 8;                   // version 0 until the header is complete; features: SSR ack
        l.w(o + 8) = 0 | 2u << 16;              // local pid 0, remote pid 2
        l.w(o + 12) = 16;                       // 16 entries, none valid yet
        l.w(o + 16) = 0;
        const char entry[16] = "master-kernel";
        for (unsigned k = 0; k < 16; k += 4) l.w(o + 20 + k) = le32(reinterpret_cast<const uint8_t *>(entry) + k);
        l.w(o + 36) = 0;
        __asm__ volatile("dsb sy" ::: "memory");
        l.w(o + 12) = 16 | 1u << 16;            // one valid entry
        __asm__ volatile("dsb sy" ::: "memory");
        l.w(o + 4) = 1u << 8 | 1;               // version 1: the item is valid
        __asm__ volatile("dsb sy" ::: "memory");
        *l.kick = 1u << 10;
        IOLog("s9adsp: smp2p: our item 429 at %#x, \"master-kernel\" published, kicked\n", o);
    } else IOLog("s9adsp: smp2p: item 429 allocation: %lld\n", out);
    l.features = 1;
    l.apr.lcid = 1;
    l.ipcrtr.lcid = 2;
    l.ssr.lcid = 3;
    l.frpc.lcid = 4;
    l.apps2.lcid = 5;
    l.rpc.lcid = 0xffff;   // not on this link
    l.w(l.desc + 8) = 0;
    l.w(l.desc + 4) = 0;
    __asm__ volatile("dsb sy" ::: "memory");
    glCmd(l, kVersion, 1, l.features);
    IOLog("s9adsp: glink: started, descriptor %#x, our FIFO %#x, theirs %#x (%u bytes)\n", l.desc, l.tx, l.rx, l.rxBytes);
    for (unsigned tick = 1; !l.failed; tick++) {
        glPoll(l);
        if (tick == 200 && !l.apr.openRemote && !l.aprOpenSent) {
            const char name[] = "apr_audio_svc";
            uint32_t open[2 + 4] = {kOpen | l.apr.lcid << 16, sizeof name};
            memcpy(&open[2], name, sizeof name);
            glTx(l, open, 8 + ((sizeof name + 7) & ~7u), nullptr, 0);
            l.aprOpenSent = true;
            IOLog("s9adsp: glink: no open from the ADSP after 2 s; apr_audio_svc opened from our side\n");
        }
        if (l.apr.openAcked && l.apr.openRemote && !(tick % 100)) {
            if (l.aprReady != 1 && l.aprStateAsks < 60) {l.aprStateAsks++; aprSend(l, kAprSvcCore, kAvcsGetState, l.aprStateAsks, nullptr, 0);}
            else if (l.aprReady == 1 && !l.aprVersionsAsked) {l.aprVersionsAsked = true; aprSend(l, kAprSvcCore, kAvcsGetVersions, 100, nullptr, 0);}
        }
        if (gAdspLevel >= 4 && l.aprVersionsAsked) {if (gAdspLevel >= 5) {playStep(l); micStep(l);} else toneStep(l);}
        if (tick == 500 || tick == 3000 || !(tick % 30000)) {adspLinkReport(l, tick / 100); adspSelfReport(l);}
        IOSleep(10);
    }
    adspLinkReport(l, 0);
}

// ---- The modem's link (s9mss=6): SMP2P and GLINK on the APPS<->MODEM partition (host 1), then QRTR ----
// mss7 found the modem's own items there once it ran: its SMP2P item 435 (local pid 1, 16 entries, none valid) and GLINK's
// descriptor 478 and FIFO 480. As for the ADSP (adsp4/5): our SMP2P item 428 ("master-kernel", kicked through APCS IPC bit 14,
// sdm845.dtsi smp2p-mpss), our FIFO 479, GLINK's version on APCS IPC bit 12 (glink-edge "modem"), and IPCRTR opened by the modem:
// its QRTR hello and service list are logged (the SLPI's QRTR code, so those lines read "s9slpi: qrtr:").
// ---- rmtfs (mss9), read only ----
// The modem keeps its EFS (NV items, calibration, IMEI) in modemst1/modemst2 (fsg the golden copy, fsc a cookie) and reaches
// them through the AP: linux-msm/rmtfs's QMI service 14. OPEN names "/boot/modem_fs1" and so on, ALLOC_BUFF asks for the shared
// buffer (0x9ba00000, the top 2 MiB of Samsung's qseecom_region, a pool only TrustZone apps use and UniXNU runs none; shared
// with MSS_MSA. mss9's 0x88f00000, mainline sdm845's rmtfs_mem in UEFI's "Removed Region", got QCOM_SCM_EINVAL_ARG from
// assign-mem; mss10's 2 MiB of XNU's RAM worked there but sits above 4 GiB, and RW_IOVEC's phys_offset is a 32-bit physical
// address, so the first read failed), RW_IOVEC
// moves 512-byte sectors between a partition and the buffer. Reads are served from the raw partition (opened read only; LUN 0
// is read only in Sdm845UfsProbe.cpp too). Every write is dropped and answered as done: the NV stays as the bootloader left
// it. fsg and fsc are on LUNs UniXNU doesn't publish; their reads are served as zeros.
constexpr uint64_t kRmtfsSize = 0x200000;
uint64_t gRmtfsPa;
struct RmtfsFile {const char *path, *media; Disk disk; bool tried; uint64_t reads, writes, zeros;};
RmtfsFile gRmtfs[4] = {{"/boot/modem_fs1", "modemst1", {}, false, 0, 0, 0}, {"/boot/modem_fs2", "modemst2", {}, false, 0, 0, 0},
                       {"/boot/modem_fsg", "fsg", {}, false, 0, 0, 0}, {"/boot/modem_fsc", "fsc", {}, false, 0, 0, 0}};
Window gRmtfsWin;
bool gRmtfsShared;

bool rmtfsOpen(RmtfsFile &f) {
    if (f.tried) return f.disk.vp != nullptr;
    f.tried = true;
    OSDictionary *matching = IOService::serviceMatching("IOMedia");
    OSIterator *media = matching ? IOService::getMatchingServices(matching) : nullptr;
    if (matching) matching->release();
    char node[48] = {};
    while (OSObject *object = media ? media->getNextObject() : nullptr) {
        IOService *medium = OSDynamicCast(IOService, object);
        OSString *bsd = medium ? OSDynamicCast(OSString, medium->getProperty("BSD Name")) : nullptr;
        if (bsd && !strcmp(medium->getName(), f.media)) {snprintf(node, sizeof node, "/dev/r%s", bsd->getCStringNoCopy()); break;}
    }
    if (media) media->release();
    if (!node[0]) {IOLog("s9mss: rmtfs: %s not published; its reads are zeros\n", f.media); return false;}
    f.disk.ctx = vfs_context_create(nullptr);
    f.disk.bounce = static_cast<uint8_t *>(IOMallocData(Disk::kBounce));
    if (!f.disk.ctx || !f.disk.bounce || vnode_open(node, FREAD, 0, 0, &f.disk.vp, f.disk.ctx)) {
        f.disk.vp = nullptr;
        IOLog("s9mss: rmtfs: %s (%s) did not open\n", f.media, node);
        return false;
    }
    IOLog("s9mss: rmtfs: %s is %s, open read only\n", f.media, node);
    return true;
}

uint32_t qmiTlvAt(const uint8_t *m, uint32_t n, uint8_t type, const uint8_t **value) {
    for (uint32_t at = 7; at + 3 <= n;) {
        const uint8_t ty = m[at];
        const uint32_t len = le16(m + at + 1);
        if (at + 3 + len > n) break;
        if (ty == type) {*value = m + at + 3; return len;}
        at += 3 + len;
    }
    *value = nullptr;
    return 0;
}

void rmtfsRx(Link &l, uint32_t node, uint32_t port, const uint8_t *m, uint32_t n) {
    if (n < 7 || m[0] != 0) {IOLog("s9mss: rmtfs: %u bytes, type %u, ignored\n", n, n ? m[0] : 0); return;}
    const uint16_t txn = le16(m + 1), msg = le16(m + 3);
    uint8_t out[64] = {2, (uint8_t)txn, (uint8_t)(txn >> 8), (uint8_t)msg, (uint8_t)(msg >> 8), 0, 0};
    uint32_t len = 7;
    auto tlv = [&](uint8_t type, const void *v, uint16_t size) {
        out[len] = type; out[len + 1] = (uint8_t)size; out[len + 2] = (uint8_t)(size >> 8);
        memcpy(out + len + 3, v, size); len += 3 + size;
    };
    uint16_t result[2] = {0, 0};
    auto fail = [&](uint16_t error) {result[0] = 1; result[1] = error;};
    const uint8_t *v = nullptr;
    static unsigned logged;
    const bool chatty = logged++ < 40;
    switch (msg) {
    case 1: {   // OPEN
        const uint32_t plen = qmiTlvAt(m, n, 1, &v);
        char path[40] = {};
        memcpy(path, v, plen < sizeof path - 1 ? plen : sizeof path - 1);
        uint32_t id = 0;
        for (unsigned i = 0; i < 4; i++) if (!strcmp(path, gRmtfs[i].path)) id = i + 1;
        if (id) rmtfsOpen(gRmtfs[id - 1]); else fail(1);
        IOLog("s9mss: rmtfs: open \"%s\": caller %u\n", path, id);
        tlv(2, result, 4);
        if (id) tlv(0x10, &id, 4);
        break;
    }
    case 2: tlv(2, result, 4); if (chatty) IOLog("s9mss: rmtfs: close\n"); break;
    case 3: {   // RW_IOVEC
        uint32_t caller = 0;
        if (qmiTlvAt(m, n, 1, &v) >= 4) caller = le32(v);
        uint8_t direction = 0;
        if (qmiTlvAt(m, n, 2, &v) >= 1) direction = v[0];
        const uint32_t vlen = qmiTlvAt(m, n, 3, &v);
        const uint32_t count = vlen ? v[0] : 0;
        if (!caller || caller > 4 || !vlen || 1 + 12 * count > vlen) {fail(2); tlv(2, result, 4); break;}
        RmtfsFile &f = gRmtfs[caller - 1];
        uint64_t sectors = 0;
        for (uint32_t i = 0; i < count && !result[0]; i++) {
            const uint32_t sector = le32(v + 1 + 12 * i), offset = le32(v + 5 + 12 * i), num = le32(v + 9 + 12 * i);
            const uint64_t bytes = (uint64_t)num * 512;
            if (offset < gRmtfsPa || offset - gRmtfsPa + bytes > kRmtfsSize) {   // an absolute address (linux-msm/rmtfs sharedmem.c)
                IOLog("s9mss: rmtfs: piece at %#x+%#llx outside the buffer\n", offset, bytes);
                fail(1);
                break;
            }
            sectors += num;
            if (direction) {f.writes += num; continue;}   // dropped: nothing reaches the NV
            volatile uint8_t *dst = reinterpret_cast<volatile uint8_t *>(gRmtfsWin.va) + (offset - gRmtfsPa);
            uint64_t done = 0;
            while (done < bytes) {
                const size_t chunk = bytes - done < 65536 ? (size_t)(bytes - done) : 65536;
                static uint8_t *buffer;
                if (!buffer) buffer = static_cast<uint8_t *>(IOMallocData(65536));
                if (!buffer) {fail(1); break;}
                if (f.disk.vp) {if (f.disk.read((uint64_t)sector * 512 + done, buffer, chunk)) {fail(1); break;}}
                else {bzero(buffer, chunk); f.zeros += chunk / 512;}
                for (size_t b = 0; b < chunk; b += 8) *reinterpret_cast<volatile uint64_t *>(dst + done + b) = *reinterpret_cast<const uint64_t *>(buffer + b);
                done += chunk;
            }
            if (!direction) f.reads += num;
        }
        __asm__ volatile("dsb sy" ::: "memory");
        if (chatty || result[0]) IOLog("s9mss: rmtfs: %s %llu sectors of %s in %u pieces%s: %s\n", direction ? "write" : "read", sectors, f.media,
                                       count, direction ? " (dropped)" : "", result[0] ? "failed" : "done");
        tlv(2, result, 4);
        break;
    }
    case 4: {   // ALLOC_BUFF
        uint32_t size = 0;
        if (qmiTlvAt(m, n, 2, &v) >= 4) size = le32(v);
        const uint64_t at = gRmtfsPa;
        if (!gRmtfsShared || size > kRmtfsSize) fail(1);
        IOLog("s9mss: rmtfs: alloc %#x bytes: %s %#llx\n", size, result[0] ? "refused" : "at", at);
        tlv(2, result, 4);
        if (!result[0]) tlv(0x10, &at, 8);
        break;
    }
    case 5: {const uint8_t status = 0; tlv(2, result, 4); tlv(0x10, &status, 1); break;}
    default: IOLog("s9mss: rmtfs: message %#x unknown\n", msg); fail(2); tlv(2, result, 4); break;
    }
    out[5] = (uint8_t)(len - 7); out[6] = (uint8_t)((len - 7) >> 8);
    qrtrSend(l, 1, kRmtfsPort, node, port, out, len);
}

// ---- QMI clients on the modem (mss12): states only ----
// Requests from our port 0x4101 to the services the modem published; answers logged as states and numbers. Nothing that
// identifies the phone, the SIM or the subscriber (IMEI, IMSI, ICCID, the number) is asked for or logged.
// DMS GET_OPERATING_MODE (0x2d), and SET_OPERATING_MODE online (0x2e, mode 0) if it reports low power (1); UIM
// GET_CARD_STATUS (0x2f); NAS GET_SERVING_SYSTEM (0x24) and GET_SIGNAL_STRENGTH (0x20).
uint16_t gMssTxn = 1;
uint16_t gMssTxnService[64];
void mssQmiSend(Link &l, unsigned which, uint16_t msg, const uint8_t *tlvs, uint16_t tlvLen) {
    MssSvc &s = gMssSvc[which];
    if (!s.port) {IOLog("s9mss: qmi: service %u not published\n", s.service); return;}
    uint8_t m[64] = {0, (uint8_t)gMssTxn, (uint8_t)(gMssTxn >> 8), (uint8_t)msg, (uint8_t)(msg >> 8), (uint8_t)tlvLen, (uint8_t)(tlvLen >> 8)};
    if (tlvLen) memcpy(m + 7, tlvs, tlvLen);
    gMssTxnService[gMssTxn % 64] = (uint16_t)s.service;
    gMssTxn++;
    qrtrSend(l, 1, kQmiClientPort, s.node, s.port, m, 7 + tlvLen);
}
void mssLocRx(Link &l, uint8_t type, uint16_t msg, const uint8_t *m, uint32_t n);
void mssQmiRx(Link &l, uint32_t port, const uint8_t *m, uint32_t n) {
    if (n < 7) return;
    const uint8_t type = m[0];
    const uint16_t txn = le16(m + 1), msg = le16(m + 3);
    uint16_t service = type == 2 ? gMssTxnService[txn % 64] : 0;
    if (type == 4) for (auto &s : gMssSvc) if (s.port && s.port == port) service = (uint16_t)s.service;
    if (service == 16) {mssLocRx(l, type, msg, m, n); return;}
    const uint8_t *v = nullptr;
    uint16_t result = 0xffff, error = 0xffff;
    if (qmiTlvAt(m, n, 2, &v) >= 4) {result = le16(v); error = le16(v + 2);}
    if (type == 4) {
        static unsigned shown;
        if (shown++ < 12) IOLog("s9mss: qmi: service %u indication %#x, %u bytes\n", service, msg, n);
        return;
    }
    if (type != 2) return;
    if (result) {IOLog("s9mss: qmi: service %u message %#x: error %#x\n", service, msg, error); return;}
    uint32_t len = 0;
    if (service == 2 && msg == 0x2d && (len = qmiTlvAt(m, n, 1, &v)) >= 1) {
        static const char *const kModes[] = {"online", "low power", "factory test", "offline", "resetting", "shutting down",
                                              "persistent low power", "mode-only low power"};
        IOLog("s9mss: qmi: DMS operating mode %u (%s)\n", v[0], v[0] < 8 ? kModes[v[0]] : "?");
        if (v[0] == 1) {
            const uint8_t online[] = {1, 1, 0, 0};
            mssQmiSend(l, 0, 0x2e, online, sizeof online);
            IOLog("s9mss: qmi: DMS set operating mode online sent\n");
        }
    } else if (service == 2 && msg == 0x2e) {
        IOLog("s9mss: qmi: DMS set operating mode: done\n");
    } else if (service == 11 && msg == 0x2f && (len = qmiTlvAt(m, n, 0x10, &v)) >= 9) {
        const uint8_t cards = v[8];
        uint32_t at = 9;
        for (unsigned c = 0; c < cards && at + 6 <= len; c++) {
            const uint8_t state = v[at], upin = v[at + 1], error2 = v[at + 4], apps = v[at + 5];
            IOLog("s9mss: qmi: UIM card %u: state %u (%s), upin %u, error %u, %u apps\n", c, state,
                  state == 0 ? "absent" : state == 1 ? "present" : state == 2 ? "error" : "?", upin, error2, apps);
            at += 6;
            for (unsigned a = 0; a < apps && at + 7 <= len; a++) {
                // type, state, perso state, perso feature, perso retries, perso unblock retries, aid length, aid,
                // universal pin, pin1 state/retries/puk retries, pin2 state/retries/puk retries
                const uint8_t appType = v[at], appState = v[at + 1], aid = v[at + 6];
                IOLog("s9mss: qmi: UIM card %u app %u: type %u, state %u\n", c, a, appType, appState);
                at += 7 + aid + 7;
            }
        }
    } else if (service == 3 && msg == 0x24 && (len = qmiTlvAt(m, n, 1, &v)) >= 5) {
        static const char *const kReg[] = {"not registered", "registered", "searching", "denied", "unknown"};
        IOLog("s9mss: qmi: NAS serving system: %s, cs %u, ps %u, network %u, %u radio interfaces%s%u\n", v[0] < 5 ? kReg[v[0]] : "?",
              v[1], v[2], v[3], v[4], v[4] ? ", first " : "", v[4] && len > 5 ? v[5] : 0);
    } else if (service == 3 && msg == 0x20 && (len = qmiTlvAt(m, n, 1, &v)) >= 2) {
        IOLog("s9mss: qmi: NAS signal strength %d dBm on radio interface %u\n", (int8_t)v[0], v[1]);
    } else IOLog("s9mss: qmi: service %u message %#x answered, %u bytes\n", service, msg, n);
}

// ---- GPS (mss13, s9mss=7): QMI LOC, service 16 ----
// REG_EVENTS (0x21) for position reports (bit 0) and satellite info (bit 1), then START (0x22): session 1, periodic. The
// position report (0x24) is logged as its session status and horizontal uncertainty only: never the coordinates (they are the
// user's location). Satellite info (0x25): how many, how many with a signal, the strongest (dB-Hz), every 30 s.
// mss14: mss13's engine answered but sent no satellite list in ten minutes, so ask it why: its state and fix session events, its
// lock (GET_ENGINE_LOCK 0x3b) and mode (GET_OPERATION_MODE 0x4b). It gets the time (INJECT_UTC_TIME 0x38), standalone mode
// (SET_OPERATION_MODE 0x4a: no network help to wait for), intermediate reports, and an unlock if it says it is locked. The modem
// may save these to its EFS, whose writes our rmtfs drops.
// s9gps-parse-begin (experiments/modem/gps-parse-test.sh builds this part on the Mac and feeds it made-up reports)
// The latest fix, for sysctl debug.s9gps and package/s9tools/s9gps.m. Floats stay as the modem's IEEE bits: the kernel has no
// floating point. `have`: bit 0 sea level altitude and its uncertainty, 1 speed, 2 speed uncertainty, 3 heading, 4 heading uncertainty, 5 UTC.
struct S9Gps {
    uint32_t size, fixes;               // fixes: 0 = none yet
    uint64_t ns, lat, lon, utcMs;       // ns: uptime of the fix; lat, lon: doubles' bits, degrees
    uint32_t horUnc, alt, vertUnc, speed, speedUnc, heading, headingUnc, have;   // floats' bits: m, m/s, degrees
    uint32_t reports, lastStatus, searched, heard;
};
// A position report (0x24) into a fix: false unless the session succeeded or is in progress, and latitude, longitude and the
// circular uncertainty are all there and in range. Field numbers as in libqmi's qmi-service-loc.json.
bool gpsParse(const uint8_t *m, uint32_t n, S9Gps *g) {
    const uint8_t *v = nullptr;
    if (qmiTlvAt(m, n, 1, &v) < 4 || le32(v) > 1) return false;
    if (qmiTlvAt(m, n, 0x10, &v) < 8) return false;
    g->lat = le64(v);
    if (qmiTlvAt(m, n, 0x11, &v) < 8) return false;
    g->lon = le64(v);
    if (qmiTlvAt(m, n, 0x12, &v) < 4) return false;
    g->horUnc = le32(v);
    // as integers: 90.0 is 0x4056800000000000, 180.0 is 0x4066800000000000 (NaN and infinity are above both)
    if ((g->lat & ~(1ull << 63)) > 0x4056800000000000ull || (g->lon & ~(1ull << 63)) > 0x4066800000000000ull) return false;
    if (!g->horUnc || g->horUnc >= 0x7f800000) return false;
    g->have = 0;
    const auto take = [&](uint8_t type, uint32_t *to) {
        const uint8_t *f = nullptr;
        if (qmiTlvAt(m, n, type, &f) < 4 || (le32(f) & 0x7f800000) == 0x7f800000) return false;
        *to = le32(f);
        return true;
    };
    if (take(0x1b, &g->alt) && take(0x1c, &g->vertUnc)) g->have |= 1;
    if (take(0x18, &g->speed)) g->have |= 2;
    if (take(0x19, &g->speedUnc)) g->have |= 4;
    if (take(0x20, &g->heading)) g->have |= 8;
    if (take(0x21, &g->headingUnc)) g->have |= 16;
    if (qmiTlvAt(m, n, 0x25, &v) >= 8) {g->utcMs = le64(v); g->have |= 32;}
    return true;
}
// s9gps-parse-end
S9Gps gGps = {};
uint32_t gGpsGen;                       // odd while gGps is being written; s9gpsSysctl reads it before and after its copy
void gpsWrite(const S9Gps &next) {
    __atomic_store_n(&gGpsGen, gGpsGen + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    gGps = next;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __atomic_store_n(&gGpsGen, gGpsGen + 1, __ATOMIC_RELAXED);
}
void mssLocTime(Link &l) {
    clock_sec_t sec = 0;
    clock_usec_t usec = 0;
    clock_get_calendar_microtime(&sec, &usec);
    if (sec < 1700000000) {IOLog("s9mss: loc: the clock isn't set; no time given\n"); return;}
    const uint64_t ms = (uint64_t)sec * 1000 + usec / 1000;
    const uint32_t unc = 2000;
    uint8_t t[18] = {1, 8, 0};                                               // TLV 1: u64 UTC ms; TLV 2: u32 uncertainty ms
    memcpy(t + 3, &ms, 8);
    t[11] = 2; t[12] = 4; t[13] = 0;
    memcpy(t + 14, &unc, 4);
    mssQmiSend(l, 3, 0x38, t, sizeof t);
}
void mssLocSession(Link &l) {
    const uint8_t start[] = {1, 1, 0, 1, 0x10, 4, 0, 1, 0, 0, 0,             // TLV 1: session 1; TLV 0x10: recurrence periodic
                             0x12, 4, 0, 1, 0, 0, 0, 0x13, 4, 0, 0xe8, 3, 0, 0};   // 0x12: intermediate reports on; 0x13: 1000 ms
    mssQmiSend(l, 3, 0x22, start, sizeof start);
}
void mssLocStart(Link &l) {
    // TLV 1: u64 event mask: position, satellites, time wanted (bit 4), position wanted (6), engine state (7), fix session (8)
    const uint8_t reg[] = {1, 8, 0, 0xd3, 1, 0, 0, 0, 0, 0, 0};
    mssQmiSend(l, 3, 0x21, reg, sizeof reg);
    mssQmiSend(l, 3, 0x3b, nullptr, 0);
    mssQmiSend(l, 3, 0x4b, nullptr, 0);
    mssLocTime(l);
    const uint8_t standalone[] = {1, 4, 0, 4, 0, 0, 0};
    mssQmiSend(l, 3, 0x4a, standalone, sizeof standalone);
    mssLocSession(l);
    IOLog("s9mss: loc: events registered, time and standalone mode given, session 1 started\n");
}
void mssLocRx(Link &l, uint8_t type, uint16_t msg, const uint8_t *m, uint32_t n) {
    const uint8_t *v = nullptr;
    if (type == 2) {
        uint16_t result = 0xffff, error = 0xffff;
        if (qmiTlvAt(m, n, 2, &v) >= 4) {result = le16(v); error = le16(v + 2);}
        IOLog("s9mss: loc: message %#x: %s (error %#x)\n", msg, result ? "failed" : "done", error);
        return;
    }
    static uint64_t lastSv;
    uint64_t now = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &now);
    if (msg == 0x25) {
        const uint32_t len = qmiTlvAt(m, n, 0x10, &v);
        const unsigned count = len ? v[0] : 0, stride = count ? (len - 1) / count : 0;
        unsigned heard = 0, searching = 0, tracking = 0;
        uint32_t best = 0;
        for (unsigned i = 0; i < count && stride >= 28; i++) {
            const uint32_t state = le32(v + 1 + stride * i + 11);
            searching += state == 2;
            tracking += state == 3;
            const uint32_t snr = milli(le32(v + 1 + stride * i + 24));
            if (snr) heard++;
            if (snr > best) best = snr;
        }
        S9Gps next = gGps;
        next.searched = count; next.heard = heard;
        gpsWrite(next);
        if (now - lastSv < 30000000000ull && lastSv) return;
        lastSv = now;
        IOLog("s9mss: loc: %u satellites in the list (%u-byte entries), %u searched, %u tracked, %u heard, strongest %u.%u dB-Hz\n", count,
              stride, searching, tracking, heard, best / 1000, best % 1000 / 100);
    } else if (msg == 0x24) {
        static unsigned reports;
        reports++;
        uint32_t status = 0xffffffff, unc = 0;
        if (qmiTlvAt(m, n, 1, &v) >= 4) status = le32(v);
        if (qmiTlvAt(m, n, 0x12, &v) >= 4) unc = milli(le32(v));   // circular; 0x13 is the ellipse's minor axis
        S9Gps next = gGps;
        if (gpsParse(m, n, &next)) {next.fixes++; next.ns = now;}
        else next = gGps;               // a failed or partial report leaves the last fix alone
        next.reports = reports; next.lastStatus = status;
        gpsWrite(next);
        static const char *const kStatus[] = {"success", "in progress", "general failure", "timeout", "user end",
                                              "bad parameter", "phone offline", "engine locked"};   // qmiLocSessionStatusEnumT
        if (reports <= 5 || status == 0) IOLog("s9mss: loc: position report %u: %s, horizontal uncertainty %u m (coordinates not logged)\n",
                                               reports, status < 8 ? kStatus[status] : "?", unc / 1000);
    } else if (msg == 0x3b || msg == 0x4b || msg == 0x38 || msg == 0x4a || msg == 0x3a) {
        // the answer proper of a request: TLV 1 status (0 success), 0x10 the value
        uint32_t status = 0xffffffff, value = 0xffffffff;
        if (qmiTlvAt(m, n, 1, &v) >= 4) status = le32(v);
        if (qmiTlvAt(m, n, 0x10, &v) >= 4) value = le32(v);
        static const char *const kLock[] = {"?", "none", "its own sessions", "the network's", "all"};
        static const char *const kMode[] = {"?", "default", "MS based", "MS assisted", "standalone", "cell ID", "WWAN"};
        if (msg == 0x3b) {
            IOLog("s9mss: loc: engine lock: status %u, lock %u (%s)\n", status, value, value < 5 ? kLock[value] : "?");
            if (!status && value > 1 && value < 5) {
                const uint8_t none[] = {1, 4, 0, 1, 0, 0, 0};
                mssQmiSend(l, 3, 0x3a, none, sizeof none);
                mssLocSession(l);
                IOLog("s9mss: loc: unlock sent, session 1 started again\n");
            }
        } else if (msg == 0x4b) IOLog("s9mss: loc: operation mode: status %u, mode %u (%s)\n", status, value, value < 7 ? kMode[value] : "?");
        else IOLog("s9mss: loc: %s: status %u\n", msg == 0x38 ? "time given" : msg == 0x4a ? "standalone mode" : "unlock", status);
    } else if (msg == 0x2b || msg == 0x2c) {
        static unsigned changes;
        const uint32_t state = qmiTlvAt(m, n, 1, &v) >= 4 ? le32(v) : 0;
        if (changes++ < 40) IOLog("s9mss: loc: %s\n", msg == 0x2b ? (state == 1 ? "engine on" : state == 2 ? "engine off" : "engine state ?")
                                                                  : (state == 1 ? "fix session began" : state == 2 ? "fix session ended" : "fix session ?"));
    } else if (msg == 0x28) {
        static unsigned asked;
        if (asked++ < 8) IOLog("s9mss: loc: the engine asks for the time\n");
        mssLocTime(l);
    } else {
        static unsigned other;
        if (other++ < 8) IOLog("s9mss: loc: indication %#x, %u bytes\n", msg, n);
    }
}

void mssSmp2pReport(Link &l) {
    uint32_t at = 0, size = 0;
    if (!findItem(l, 435, &at, &size)) {IOLog("s9mss: smp2p 435 not found\n"); return;}
    const uint32_t counts = l.w(at + 12), valid = counts >> 16;
    IOLog("s9mss: smp2p 435: %#x, pids %#x, entries %u of %u, flags %#x\n", l.w(at + 4), l.w(at + 8), valid, counts & 0xffff, l.w(at + 16));
    for (unsigned i = 0; i < valid && i < 16; i++) {
        char name[17] = {};
        for (unsigned k = 0; k < 16; k += 4) {const uint32_t v = l.w(at + 20 + 20 * i + k); memcpy(name + k, &v, 4);}
        IOLog("s9mss: smp2p 435:   \"%s\" = %#x\n", name, l.w(at + 20 + 20 * i + 16));
    }
}
void mssLinkRun() {
    {
        if (mapWindow(gRmtfsWin, 0x9ba00000, kRmtfsSize)) {
            gRmtfsPa = 0x9ba00000;
            for (uint64_t b = 0; b < kRmtfsSize; b += 8) *reinterpret_cast<volatile uint64_t *>(gRmtfsWin.va + b) = 0;
            __asm__ volatile("dsb sy" ::: "memory");
        }
        const int64_t shared = gRmtfsPa ? mssAssignVm(gRmtfsPa, kRmtfsSize, kFromHlos, 1, kToBoth, 2) : -101;
        gRmtfsShared = !shared && gRmtfsWin.va;
        IOLog("s9mss: rmtfs: buffer %#llx (2 MiB, qseecom_region's top) to HLOS and MSS_MSA: %lld\n", gRmtfsPa, shared);
    }
    if (!gMssLink) gMssLink = static_cast<Link *>(IOMallocZero(sizeof(Link)));
    if (!gMssLink) {IOLog("s9mss: glink: no memory for the link\n"); return;}
    Link &l = *gMssLink;
    l.host = 1; l.kickBit = 12; l.tag = "s9mss"; l.peer = "the modem";
    if (!mapWindow(l.smem, kSmemBase, kSmemSize) || !mapWindow(l.ipc, kApcsPage, 0x1000) || !mapWindow(l.mutex, kTcsrMutexSmem, 0x1000)) {
        IOLog("s9mss: glink: maps failed\n");
        return;
    }
    l.kick = reinterpret_cast<volatile uint32_t *>(l.ipc.va + 0xc);
    if (!findPartition(l)) {IOLog("s9mss: glink: no modem partition\n"); return;}
    uint32_t size = 0;
    for (unsigned i = 0; i < 300 && !(findItem(l, 478, &l.desc, &size) && size == 32 && findItem(l, 480, &l.rx, &l.rxBytes)); i++) IOSleep(100);
    if (!l.desc || !l.rx || l.rxBytes < 1024) {IOLog("s9mss: glink: the modem's descriptor or FIFO never appeared\n"); return;}
    const int64_t fifo = smemAlloc(l, 479, kFifoBytes);
    if (fifo < 0) {IOLog("s9mss: glink: FIFO allocation: %lld\n", fifo); return;}
    l.tx = (uint32_t)fifo;
    const int64_t out = smemAlloc(l, 428, 20 + 20 * 16);
    if (out >= 0) {
        const uint32_t o = (uint32_t)out;
        l.w(o) = 0x504d5324;                    // '$SMP'
        l.w(o + 4) = 1u << 8;                   // features: SSR ack; version 0 until complete
        l.w(o + 8) = 0 | 1u << 16;              // local pid 0, remote pid 1
        l.w(o + 12) = 16;
        l.w(o + 16) = 0;
        const char entry[16] = "master-kernel";
        for (unsigned k = 0; k < 16; k += 4) l.w(o + 20 + k) = le32(reinterpret_cast<const uint8_t *>(entry) + k);
        l.w(o + 36) = 0;
        __asm__ volatile("dsb sy" ::: "memory");
        l.w(o + 12) = 16 | 1u << 16;
        __asm__ volatile("dsb sy" ::: "memory");
        l.w(o + 4) = 1u << 8 | 1;
        __asm__ volatile("dsb sy" ::: "memory");
        *l.kick = 1u << 14;
        IOLog("s9mss: smp2p: our item 428 at %#x, \"master-kernel\" published, kicked\n", o);
    } else IOLog("s9mss: smp2p: item 428 allocation: %lld\n", out);
    l.features = 1;
    l.txn = 1;
    l.ipcrtr.lcid = 1;
    l.rpc.lcid = 0xffff;
    l.w(l.desc + 8) = 0;
    l.w(l.desc + 4) = 0;
    __asm__ volatile("dsb sy" ::: "memory");
    glCmd(l, kVersion, 1, l.features);
    IOLog("s9mss: glink: started, descriptor %#x, our FIFO %#x, theirs %#x (%u bytes)\n", l.desc, l.tx, l.rx, l.rxBytes);
    unsigned stage = 0;
    PE_parse_boot_argn("s9mss", &stage, sizeof stage);
    const unsigned ticks = stage >= 8 ? 0xffffffffu : stage >= 7 ? 60000 : 18000;   // s9mss=8: GPS for iOS, for as long as it runs
    for (unsigned tick = 1; !l.failed && tick <= ticks; tick++) {
        glPoll(l);
        if (stage >= 7 && tick == 2000) mssLocStart(l);
        if (tick == 1500) {mssQmiSend(l, 0, 0x2d, nullptr, 0); mssQmiSend(l, 2, 0x2f, nullptr, 0);}
        if (tick == 1500 || tick == 4500 || tick == 9000 || tick == 17000) {mssQmiSend(l, 1, 0x24, nullptr, 0); mssQmiSend(l, 1, 0x20, nullptr, 0);}
        if (tick == 200 || tick == 1000 || tick == 6000 || tick == 18000 || tick == 36000 || tick == 60000) {
            linkReport(l, tick / 100); mssSmp2pReport(l);
            for (auto &f : gRmtfs)
                if (f.reads || f.writes || f.zeros) IOLog("s9mss: rmtfs: %s: %llu sectors read, %llu zero, %llu written and dropped\n", f.media, f.reads, f.zeros, f.writes);
        }
        IOSleep(10);
    }
    linkReport(l, 0);
}

unsigned gAdspLevel;

void adspThread(void *, wait_result_t) {
    const int result = startFrom("/dev/disk0s17", kAdspImage);
    IOLog("s9adsp: start: %d\n", result);
    gAdspBusy = false;
    if (result) return;
    if (gAdspLevel >= 3) adspLinkRun();
    else watchPartition(30, kHostAdsp, "s9adsp");
}
}

// sysctl debug.s9lux: { lux in thousandths, samples so far, uptime of the last in ns }, read only, for s9als (package/s9tools/s9als.m),
// which hands it to CoreBrightness as a HID ambient light sensor. Registered at run time, so _MANUAL (Sdm845UfsProbe.cpp, s9con).
SYSCTL_DECL(_debug);
static int s9luxSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    if (proc_suser(current_proc())) return EPERM;
    struct {uint32_t milli, events; uint64_t ns;} out = {s9_slpi_lux_milli, s9_slpi_lux_events, s9_slpi_lux_ns};
    return SYSCTL_OUT(req, &out, sizeof out);
}
// sysctl debug.s9gps: the modem's latest fix (S9Gps above), for s9gps (package/s9tools/s9gps.m), which hands it to locationd. It
// is the user's location, so only root may read it: apps get it from iOS's own Location Services, with its permissions.
static int s9gpsSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    if (proc_suser(current_proc())) return EPERM;
    S9Gps out = {};
    for (unsigned i = 0; i < 100; i++) {
        const uint32_t gen = __atomic_load_n(&gGpsGen, __ATOMIC_ACQUIRE);
        if (gen & 1) {IODelay(1); continue;}
        out = gGps;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (__atomic_load_n(&gGpsGen, __ATOMIC_RELAXED) == gen) {out.size = sizeof out; return SYSCTL_OUT(req, &out, sizeof out);}
    }
    return EAGAIN;
}
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9gps, CTLTYPE_OPAQUE | CTLFLAG_RD | CTLFLAG_LOCKED | CTLFLAG_MASKED, nullptr, 0, s9gpsSysctl, "S",
                  "the modem's latest GPS fix, root only (Sdm845Slpi.cpp)");
// sysctl debug.s9sens: one line per sensor, its latest values in thousandths of its unit, samples so far and the age of the last in ms
static int s9sensSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    if (proc_suser(current_proc())) return EPERM;
    char text[800];
    unsigned used = 0;
    uint64_t now = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &now);
    for (const auto &g : gSensors)
        used += (unsigned)snprintf(text + used, sizeof text - used, "%s%s: %s%d %d %d, status %u, %u samples, %llu ms ago", used ? "\n" : "", g.type,
                                   g.known ? "" : "(absent) ", g.milli[0], g.milli[1], g.milli[2], g.status, g.events, g.events ? (now - g.ns) / 1000000ull : 0);
    return req->newptr ? EPERM : SYSCTL_OUT(req, text, used + 1);
}
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9sens, CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_LOCKED, nullptr, 0, s9sensSysctl, "A", "the sensor co-processor's readings");
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9lux, CTLTYPE_OPAQUE | CTLFLAG_RD | CTLFLAG_LOCKED | CTLFLAG_MASKED, nullptr, 0, s9luxSysctl, "S",
                  "the SLPI's ambient light (Sdm845Slpi.cpp)");

extern "C" void s9_modem_probe(void);   // Sdm845Modem.cpp (s9mss=)
extern "C" void s9_mss_mba_start(void) {
    unsigned stage = 0;
    if (PE_parse_boot_argn("s9mss", &stage, sizeof stage) && stage >= 7) sysctl_register_oid(&sysctl__debug_s9gps);
    thread_t thread = nullptr;
    if (kernel_thread_start(mssThread, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
}

extern "C" void native_sensor_interval(unsigned kind, uint32_t us) {
    if (kind > 2 || gInterval[kind] == us) return;
    gInterval[kind] = us;
    IOLog("s9slpi: iOS asks for %s every %u us\n", gSensors[kind].type, us);
}
// debug.s9lift=1: a made-up wake gesture (wakeGesture's numbers)
static int s9liftSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    int value = 0;
    const int error = sysctl_handle_int(nullptr, &value, 0, req);
    if (error || !req->newptr) return error;
    if (value < 1 || value > 4) return EINVAL;
    wakeGesture((uint8_t)value);
    return 0;
}
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9lift, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9liftSysctl, "I", "a made-up wake gesture");
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9light, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, &gLight, 0, sysctl_handle_int, "I",
                  "a made-up light level in lux for iOS, to test auto-brightness (0 the sensor's)");
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9tilt, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, &gTilt, 0, sysctl_handle_int, "I",
                  "a made-up tilt, to test rotation");
// Playback (s9adsp=5). debug.s9pcm, written: 48 kHz, 16-bit, stereo frames, at most 40 ms at once; what doesn't fit is dropped. Read: { ready, periods
// free, periods waiting, frames dropped, starts, playing }. debug.s9beep: that many beeps (1-20). debug.s9vol: the amplifiers' level, 0-0x40 (0x34).
static int s9pcmSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    if (!gPlay.lock) return ENXIO;
    if (req->newptr) {
        if (!req->newlen || req->newlen > kCopyBytes || req->newlen % 4) return EINVAL;
        IOLockLock(gPlay.lock);
        int error = gPlay.ring ? SYSCTL_IN(req, gPlay.copy, req->newlen) : ENXIO;
        if (!error) playPut(gPlay.copy, (uint32_t)req->newlen);
        IOLockUnlock(gPlay.lock);
        if (error) return error;
    }
    IOLockLock(gPlay.lock);
    const uint32_t out[6] = {gPlay.ring != nullptr, gPlay.ring ? playRoom() : 0, gPlay.wr - gPlay.rd, gPlay.dropped, gPlay.starts, gTone.step == 11};
    IOLockUnlock(gPlay.lock);
    return SYSCTL_OUT(req, out, sizeof out);
}
static int s9beepSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    int value = 0;
    const int error = sysctl_handle_int(nullptr, &value, 0, req);
    if (error || !req->newptr) return error;
    if (value < 1 || value > 20) return EINVAL;
    IOLockLock(gPlay.lock);
    const bool ready = gPlay.ring;
    if (ready) {gPlay.beepAt = 0; gPlay.beepFrames = (uint32_t)value * 28800;}
    IOLockUnlock(gPlay.lock);
    return ready ? 0 : ENXIO;
}
static int gVolume = 0x34;
static int s9volSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    int value = gVolume;
    const int error = sysctl_handle_int(nullptr, &value, 0, req);
    if (error || !req->newptr) return error;
    if (value < 0 || value > 0x40) return EINVAL;
    gVolume = value;
    s9_amp_volume((unsigned)value);   // taken at the next start of a sound
    return 0;
}
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9pcm, CTLTYPE_OPAQUE | CTLFLAG_RW | CTLFLAG_LOCKED | CTLFLAG_MASKED, nullptr, 0, s9pcmSysctl, "S", "sound for the speakers");
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9beep, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9beepSysctl, "I", "test beeps from the speakers");
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9vol, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9volSysctl, "I", "the amplifiers' level");
// debug.s9mic=<1-5>: that many seconds of the main microphone, measured and wiped ("s9mic:" in the log)
static int s9micSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    int value = (int)gMic.step;
    const int error = sysctl_handle_int(nullptr, &value, 0, req);
    if (error || !req->newptr) return error;
    if (value < 1 || value > 5) return EINVAL;
    if (gMic.step || gMicAsked) return EBUSY;
    gMicAsked = (uint32_t)value;
    return 0;
}
static int s9micgainSysctl(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    int value = gMicGain;
    const int error = sysctl_handle_int(nullptr, &value, 0, req);
    if (error || !req->newptr) return error;
    if (value < 0 || value > 40) return EINVAL;
    gMicGain = value;   // taken at the next start
    return 0;
}
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9micgain, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9micgainSysctl, "I", "the microphone's gain in dB");
// For Sdm845Thermal.cpp: one setting of a cluster's LMh, the chip's own limiter, as Linux's drivers/thermal/qcom/lmh.c and qcom_scm_lmh_dcvsh do:
// service 0x13, command 0x10, a payload of five words, arginfo QCOM_SCM_ARGS(5, RO, VAL, VAL, VAL, VAL), the arguments past the third in memory.
// function 'THML', 'CRNT', 'REL\0' or 'BCL\0'; which: 'ENBL' (1), or for THML 'HIGH', 'LOW\0', 'ARM\0' (millicelsius). 0, TrustZone's status, or -1000 (no mapping), -1001 (it doesn't know the call).
extern "C" int64_t s9_lmh_set(unsigned cluster, uint32_t function, uint32_t which, uint32_t value) {
    uint64_t available = 0, result = 0;
    if (smcFast(fast(0x06, 0x01), 1, fnid(0x13, 0x10), &available) || !available) return -1001;
    Window page;
    if (!mapWindow(page, kLmhPage, 0x1000)) return -1000;
    volatile uint32_t *p = reinterpret_cast<volatile uint32_t *>(page.va);
    const uint32_t payload[5] = {function, 0, which, 1, value};
    for (unsigned i = 0; i < 5; i++) p[i] = payload[i];
    p[16] = cluster ? 0x6370312d : 0x6370302d;   // the node; its upper half, and the version (0)
    for (unsigned i = 17; i < 20; i++) p[i] = 0;
    __asm__ volatile("dsb sy" ::: "memory");
    const uint64_t status = smcStd(standard(0x13, 0x10), 0x15, kLmhPage, &result, nullptr, 20, 0x44435653 /* DCVS */, kLmhPage + 64);
    unmapWindow(page);
    return status ? (int64_t)status : (int64_t)result;
}
extern "C" int64_t s9_lmh_profile(unsigned profile) {   // qcom_scm_lmh_profile_change
    uint64_t result = 0;
    const uint64_t status = smcStd(standard(0x13, 0x01), 1, profile, &result);
    return status ? (int64_t)status : (int64_t)result;
}
// For S9Audio. Listening starts with the first s9_mic_listen(1); it ends with s9_mic_listen(0) or half a second without a read.
extern "C" int s9_mic_listen(int on) {
    if (!gMicOut.lock || !gMicOut.ring) return ENXIO;
    IOLockLock(gMicOut.lock);
    gMicOut.wanted = on;
    gMicOut.idle = 0;
    IOLockUnlock(gMicOut.lock);
    return 0;
}
// At most frames samples, never waits: the count, 0 while the microphone is coming up or its 60 ms in hand are used up, or -1 when nobody is listening
extern "C" int s9_mic_read(int16_t *out, uint32_t frames) {
    if (!gMicOut.lock || !gMicOut.ring) return -1;
    IOLockLock(gMicOut.lock);
    if (!gMicOut.wanted) {IOLockUnlock(gMicOut.lock); return -1;}
    gMicOut.idle = 0;
    const uint32_t have = gMicOut.wr - gMicOut.rd;
    if (!gMicOut.flowing && have >= kMicLead) gMicOut.flowing = true;
    uint32_t n = gMicOut.flowing ? min(have, frames) : 0;
    if (n < frames) gMicOut.flowing = false;
    for (uint32_t i = 0; i < n; i++) {
        int16_t &s = gMicOut.ring[gMicOut.rd++ % kMicRing];
        out[i] = s;
        s = 0;
    }
    IOLockUnlock(gMicOut.lock);
    return (int)n;
}
SYSCTL_OID_MANUAL(_debug, OID_AUTO, s9mic, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_LOCKED, nullptr, 0, s9micSysctl, "I", "how loud the microphone hears it");
// For S9Audio (Sdm845AudioService.cpp), iOS's way in: the same as debug.s9pcm.
extern "C" int s9_audio_write(const void *frames, uint32_t bytes) {
    if (!gPlay.lock || bytes % 4) return EINVAL;
    IOLockLock(gPlay.lock);
    const bool ready = gPlay.ring != nullptr;
    if (ready) playPut((const uint8_t *)frames, bytes);
    IOLockUnlock(gPlay.lock);
    return ready ? 0 : ENXIO;
}
// Registers S9Audio's classes, as Sdm845BacklightProbe.cpp does for the backlight's, and publishes it.
extern kmod_info_t g_kernel_kmod_info;
extern "C" void s9_audio_service_static_init(void) __asm__("__GLOBAL__sub_I_Sdm845AudioService.cpp");
extern "C" void s9_audio_service_publish(void);
extern "C" void s9_motor_start(void);   // Sdm845Motor.cpp
static void audioServiceStart() {
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) return;
    s9_audio_service_static_init();
    if (OSMetaClass::postModLoad(handle) != kOSReturnSuccess) return;
    s9_motor_start();
    s9_audio_service_publish();
}
extern "C" void s9_slpi_probe(void) {
    s9_modem_probe();
    unsigned adsp = 0;
    if (PE_parse_boot_argn("s9adsp", &adsp, sizeof adsp) && adsp >= 2) {
        gAdspLevel = adsp;
        gAdspBusy = true;
        if (adsp >= 5 && (gPlay.copy = (uint8_t *)IOMallocData(kCopyBytes)) && (gPlay.lock = IOLockAlloc())) {
            sysctl_register_oid(&sysctl__debug_s9pcm);
            sysctl_register_oid(&sysctl__debug_s9beep);
            sysctl_register_oid(&sysctl__debug_s9vol);
            gMicOut.lock = IOLockAlloc();
            gMicOut.ring = (int16_t *)IOMallocZeroData(kMicRing * 2);
            sysctl_register_oid(&sysctl__debug_s9mic);
            sysctl_register_oid(&sysctl__debug_s9micgain);
            audioServiceStart();
        }
        thread_t thread = nullptr;
        if (kernel_thread_start(adspThread, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
        else gAdspBusy = false;
    }
    unsigned level = 0;
    if (!PE_parse_boot_argn("s9slpi", &level, sizeof level) || !level) return;
    if (level == 1) {scmProbe(); smemProbe(); qmpProbe(); return;}
    gLevel = level;
    if (level >= 3) {sysctl_register_oid(&sysctl__debug_s9lux); sysctl_register_oid(&sysctl__debug_s9sens); sysctl_register_oid(&sysctl__debug_s9tilt); sysctl_register_oid(&sysctl__debug_s9light); sysctl_register_oid(&sysctl__debug_s9lift);}
    smemProbe();
    thread_t thread = nullptr;
    if (kernel_thread_start(slpiThread, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
}
