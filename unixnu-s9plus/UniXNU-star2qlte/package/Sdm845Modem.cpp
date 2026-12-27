// The modem DSP (MSS, Hexagon v65), for cellular and GPS later. s9mss=<stage>, off by default.
//
// The S9's TrustZone refuses the modem through PAS (pas is-supported(4) answers 0xffcfffc0), so it starts as mainline's
// qcom_q6v5_mss.c does for sdm845_mss ("self-auth"): power and clocks, the MBA (mba.mbn) copied in and booted, which unlocks
// the XPUs and then authenticates the modem's headers and segments through the RMB registers. Addresses from the S9 tree's
// qcom,mss@4080000 (hwinfo/running.dts) and mainline's sdm845.dtsi, which agree:
//   qdsp6 0x04080000 (0x408), rmb 0x04180000 (0x48), halt q6/modem/nc in TCSR 0x01f63000/0x01f65000/0x01f64000,
//   mss_restart = AOSS 0x0c2b0000 (reset-qcom-aoss, AOSS_CC_MSS_RESTART), pdc_reset = PDC 0x0b2e0100 bit 9 (PDC_MODEM_SYNC_RESET),
//   modem_region 0x8e000000 (120 MB, exactly modem.mdt's span), pil_mba_region 0x96500000 (2 MB).
//
// Stage 1 (mss1) only reads what is always clocked: the GCC branches the modem needs, the three AXI halt blocks, the AOSS
// reset and the PDC sync reset. It touches nothing in the MSS itself: its registers are unclocked until the GCC branches and
// rails are on, and an unclocked read can hang the bus.

#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <pexpert/pexpert.h>

namespace {
constexpr uint64_t kGcc = 0x00100000, kGccSize = 0x1f0000;
constexpr uint64_t kTcsrHalt = 0x01f63000, kTcsrHaltSize = 0x3000;   // q6 +0, nc +0x1000, modem +0x2000
constexpr uint64_t kAossMssRestart = 0x0c2b0000, kPdcSync = 0x0b2e0100;
constexpr uint64_t kQdsp6 = 0x04080000, kRmb = 0x04180000;

struct Branch {const char *name; uint32_t halt, enable, mask;};
// gcc-sdm845.c: halt_reg (bit 31 CLK_OFF), enable_reg/enable_mask (a CBCR's bit 0, or a vote in 0x52004)
const Branch kBranches[] = {
    {"mss_cfg_ahb (iface)", 0x8a000, 0x8a000, 1u << 0},
    {"mss_q6_memnoc_axi (bus)", 0x8a154, 0x8a154, 1u << 0},
    {"boot_rom_ahb (mem)", 0x38004, 0x52004, 1u << 10},
    {"mss_gpll0_div (gpll0_mss)", 0, 0x52004, 1u << 17},
    {"mss_snoc_axi (snoc_axi)", 0x8a150, 0x8a150, 1u << 0},
    {"mss_mfab_axis (mnoc_axi)", 0x8a004, 0x8a004, 1u << 0},
    {"prng_ahb (prng)", 0x34004, 0x52004, 1u << 13},
};

struct Map {
    IOMemoryMap *map = nullptr;
    volatile uint8_t *va = nullptr;
    bool open(uint64_t pa, uint64_t size) {
        IODeviceMemory *d = IODeviceMemory::withRange(pa, size);
        map = d ? d->map(kIOMapInhibitCache) : nullptr;
        if (d) d->release();
        va = map ? reinterpret_cast<volatile uint8_t *>(map->getVirtualAddress()) : nullptr;
        return va != nullptr;
    }
    uint32_t rd(uint32_t off) const {return *reinterpret_cast<volatile uint32_t *>(va + off);}
    ~Map() {if (map) map->release();}
};

void probe() {
    {
        Map gcc;
        if (!gcc.open(kGcc, kGccSize)) {IOLog("s9mss: gcc map failed\n"); return;}
        for (const Branch &b : kBranches) {
            const uint32_t en = gcc.rd(b.enable), halt = b.halt ? gcc.rd(b.halt) : 0;
            IOLog("s9mss: gcc %s: enable %#x (%s)%s%#x%s\n", b.name, en, (en & b.mask) ? "on" : "off", b.halt ? ", cbcr " : "",
                  halt, b.halt ? ((halt >> 31) ? " (clock off)" : " (clock running)") : "");
        }
    }
    {
        Map tcsr;
        if (!tcsr.open(kTcsrHalt, kTcsrHaltSize)) {IOLog("s9mss: tcsr map failed\n"); return;}
        static const struct {const char *name; uint32_t off;} halts[] = {{"q6", 0}, {"nc", 0x1000}, {"modem", 0x2000}};
        for (const auto &h : halts)   // AXI_HALTREQ +0, AXI_HALTACK +4, AXI_IDLE +8
            IOLog("s9mss: axi halt %s: req %#x ack %#x idle %#x\n", h.name, tcsr.rd(h.off), tcsr.rd(h.off + 4), tcsr.rd(h.off + 8));
    }
    {
        Map aoss, pdc;
        if (aoss.open(kAossMssRestart, 0x1000)) IOLog("s9mss: aoss mss_restart %#x\n", aoss.rd(0));
        if (pdc.open(kPdcSync & ~0xfffull, 0x1000))
            IOLog("s9mss: pdc sync reset %#x (modem bit 9 %s)\n", pdc.rd(kPdcSync & 0xfff), (pdc.rd(kPdcSync & 0xfff) >> 9) & 1 ? "set" : "clear");
    }
}

// Stage 2 (mss2): mss1 found the MSS config clock (gcc_mss_cfg_ahb, its register interface) already running from the
// bootloader, the MSS out of reset and the other clocks off. With that clock on, the QDSP6SS and RMB registers can be read;
// still nothing is written. Only if the CBCR still says running at the moment of reading.
void readMss() {
    Map gcc;
    if (!gcc.open(kGcc, kGccSize)) return;
    if (gcc.rd(0x8a000) >> 31) {IOLog("s9mss: mss config clock is off; QDSP6SS and RMB not read\n"); return;}
    Map q6, rmb;
    if (!q6.open(kQdsp6, 0x1000) || !rmb.open(kRmb, 0x1000)) {IOLog("s9mss: qdsp6/rmb map failed\n"); return;}
    static const struct {const char *name; uint32_t off;} qregs[] = {
        {"reset", 0x014}, {"gfmux", 0x020}, {"pwr_ctl", 0x030}, {"sleep cbcr", 0x03c}, {"mem_pwr", 0x0b0},
        {"strap_acc", 0x110}, {"boot_core_start", 0x400}, {"boot_cmd", 0x404}};
    for (const auto &r : qregs) IOLog("s9mss: qdsp6ss %s (%#x): %#x\n", r.name, r.off, q6.rd(r.off));
    static const struct {const char *name; uint32_t off;} rregs[] = {
        {"mba image", 0x00}, {"pbl status", 0x04}, {"mba command", 0x08}, {"mba status", 0x0c}, {"pmi meta", 0x10},
        {"pmi code start", 0x14}, {"pmi code length", 0x18}, {"mss status", 0x40}, {"alt reset", 0x44}};
    for (const auto &r : rregs) IOLog("s9mss: rmb %s (%#x): %#x\n", r.name, r.off, rmb.rd(r.off));
}

// Stage 3 (mss3): power, clocks and reset as mainline's q6v5_mba_load does up to the MBA, and nothing further: the core is
// not started and no memory is handed over. Then QDSP6SS and RMB are read again.
//  1. proxy power domains: cx.lvl, mx.lvl, mss.lvl at their highest level in cmd-db's table (genpd's INT_MAX)
//  2. proxy clocks: xo (always on here) and prng (vote 0x52004 bit 13)
//  3. reset clocks: iface (on already) and snoc_axi (CBCR 0x8a150)
//  4. q6v5_reset_deassert with has_alt_reset: PDC sync reset bit 9 set, RMB alt reset 1, AOSS restart 1 then 0, alt reset 0,
//     PDC bit clear
//  5. active clocks: bus (0x8a154), mem (boot_rom vote bit 10), gpll0_mss (vote bit 17), mnoc_axi (0x8a004)
extern "C" bool s9_rpmh_send(uint32_t addr, uint32_t data, bool read, uint32_t *response);   // Sdm845Dwc3.cpp

// cmd-db (0x85fe0000): an arc's address and its level count (aux data: little-endian u16 levels), as Sdm845GpuProbe.cpp reads it
bool arcInfo(const char *want, uint32_t *addr, unsigned *levels, uint16_t *top) {
    Map db;
    if (!db.open(0x85fe0000, 0x20000) || db.rd(4) != 0x0c0330dbu) return false;
    const volatile uint8_t *b = db.va;
    const unsigned data = 8 + 8 * 16 + 8;
    for (unsigned s = 0; s < 8; s++) {
        const volatile uint8_t *h = b + 8 + 16 * s;
        const unsigned hoff = h[2] | h[3] << 8, doff = h[4] | h[5] << 8, cnt = h[6] | h[7] << 8;
        for (unsigned e = 0; e < cnt; e++) {
            const unsigned at = data + hoff + 24 * e;
            if (at + 24 > 0x20000) break;
            char id[9] = {};
            for (unsigned k = 0; k < 8; k++) id[k] = (char)b[at + k];
            if (strncmp(id, want, 8)) continue;
            *addr = db.rd(at + 16);
            const unsigned len = b[at + 20] | b[at + 21] << 8, aoff = b[at + 22] | b[at + 23] << 8;
            unsigned n = 0;
            for (; n < len / 2 && n < 16 && data + doff + aoff + 2 * n + 2 <= 0x20000; n++) {
                const uint16_t level = (uint16_t)(b[data + doff + aoff + 2 * n] | b[data + doff + aoff + 2 * n + 1] << 8);
                if (n && !level) break;   // mainline rpmhpd: the table ends at the first zero after the first entry
                *top = level;
            }
            *levels = n;
            return true;
        }
    }
    return false;
}

bool branchOn(Map &gcc, uint32_t cbcr, const char *name) {
    *reinterpret_cast<volatile uint32_t *>(gcc.va + cbcr) = gcc.rd(cbcr) | 1u;
    for (unsigned i = 0; i < 200; i++) {if (!(gcc.rd(cbcr) >> 31)) return true; IODelay(10);}
    IOLog("s9mss: clock %s (cbcr %#x) stayed off: %#x\n", name, cbcr, gcc.rd(cbcr));
    return false;
}
void vote(Map &gcc, uint32_t bit) {
    volatile uint32_t *v = reinterpret_cast<volatile uint32_t *>(gcc.va + 0x52004);
    *v = *v | 1u << bit;
    __asm__ volatile("dsb sy" ::: "memory");
    IODelay(50);
}

bool powerUp() {
    static const char *const arcs[3] = {"cx.lvl", "mx.lvl", "mss.lvl"};
    for (const char *name : arcs) {
        uint32_t addr = 0; unsigned levels = 0; uint16_t top = 0;
        if (!arcInfo(name, &addr, &levels, &top) || !levels) {IOLog("s9mss: cmd-db has no %s\n", name); return false;}
        uint32_t before = 0, after = 0;
        s9_rpmh_send(addr, 0, true, &before);
        const bool ok = s9_rpmh_send(addr, levels - 1, false, nullptr);
        s9_rpmh_send(addr, 0, true, &after);
        IOLog("s9mss: %s at %#x: %u levels (top %u); voted %u: %s; vote read back %#x -> %#x\n", name, addr, levels, top, levels - 1,
              ok ? "sent" : "failed", before, after);
        if (!ok) return false;
    }
    Map gcc, rmb, aoss, pdc;
    if (!gcc.open(kGcc, kGccSize) || !rmb.open(kRmb, 0x1000) || !aoss.open(kAossMssRestart, 0x1000) || !pdc.open(kPdcSync & ~0xfffull, 0x1000))
        return false;
    vote(gcc, 13);                                    // prng
    if (!branchOn(gcc, 0x8a000, "iface") || !branchOn(gcc, 0x8a150, "snoc_axi")) return false;
    volatile uint32_t *pdcReg = reinterpret_cast<volatile uint32_t *>(pdc.va + (kPdcSync & 0xfff));
    volatile uint32_t *alt = reinterpret_cast<volatile uint32_t *>(rmb.va + 0x44);
    volatile uint32_t *restart = reinterpret_cast<volatile uint32_t *>(aoss.va);
    *pdcReg = *pdcReg | 1u << 9; __asm__ volatile("dsb sy" ::: "memory");
    *alt = 1; __asm__ volatile("dsb sy" ::: "memory");
    *restart = 1; __asm__ volatile("dsb sy" ::: "memory");
    IODelay(300);
    *restart = 0; __asm__ volatile("dsb sy" ::: "memory");
    IODelay(300);
    *alt = 0; __asm__ volatile("dsb sy" ::: "memory");
    *pdcReg = *pdcReg & ~(1u << 9); __asm__ volatile("dsb sy" ::: "memory");
    IOLog("s9mss: reset pulsed; aoss %#x, pdc %#x, alt %#x\n", *restart, *pdcReg, *alt);
    vote(gcc, 10);                                    // boot_rom_ahb (mem)
    vote(gcc, 17);                                    // gpll0_mss
    const bool bus = branchOn(gcc, 0x8a154, "bus"), mnoc = branchOn(gcc, 0x8a004, "mnoc_axi");
    IOLog("s9mss: active clocks: bus %d mnoc_axi %d; vote register %#x\n", bus, mnoc, gcc.rd(0x52004));
    return bus && mnoc;
}
}  // namespace

extern "C" void s9_mss_mba_start(void);

extern "C" void s9_modem_probe(void) {
    unsigned stage = 0;
    if (!PE_parse_boot_argn("s9mss", &stage, sizeof stage) || !stage) return;
    IOLog("s9mss: stage %u\n", stage);
    probe();
    if (stage == 3) {
        const bool up = powerUp();
        IOLog("s9mss: power, clocks and reset %s\n", up ? "done" : "stopped");
    }
    if (stage >= 2 && stage < 4) readMss();
    if (stage >= 4) s9_mss_mba_start();   // Sdm845Slpi.cpp: reads mba.mbn off the modem partition, then calls back below
}

extern "C" bool s9_mss_power(void) {return powerUp();}
extern "C" void s9_mss_regs(void) {readMss();}
