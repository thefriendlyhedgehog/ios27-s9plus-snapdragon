// SPDX-License-Identifier: BSD-2-Clause-Patent
// Sdm845UfsProbe: a read-only check of the S9+'s UFS from XNU (milestone 3), before a real driver.
//
// With s9ufs=1 in the boot args it adopts the UFS host that UEFI's UFSDxe left running, the way
// UniXNU's ShengUfs (NativeUfs) does on SM8550, and logs each step to the console (pmsg):
//
//   1. the host's state (UFSHCI 2.1 at 0x1d84000) and the apps SMMU's mapping of the UFS stream
//      (0x100, mask 0xf). UEFI maps it to a context bank in bypass (translation off, VA64), as
//      Linux's qcom "bypass quirk" does, so DMA addresses are physical. This probe writes nothing to
//      the SMMU or the clocks: it stops if the mapping isn't that.
//   2. its own request list (one slot) in 1 MiB below 4 GiB that S9Log reserves, in place of UEFI's: the
//      list is stopped, its base moved, and started again
//   3. NOP OUT, bCurrentPowerMode, START STOP UNIT to the device well-known LU if it isn't active,
//      TEST UNIT READY, READ CAPACITY(10) of LUN 0
//   4. LUN 0's GPT (LBA 1 and its entries, 4096-byte blocks): the partitions with their LBAs
//
// Then it stops the request list and lets go. Nothing is ever written to the medium: the only SCSI
// commands are TEST UNIT READY, READ CAPACITY(10), READ(10) and START STOP UNIT.
//
// Offsets: the UFSHCI 2.1 register map, SDM845's mainline DT (ufshc@1d84000, apps_smmu@15000000),
// the ARM SMMUv2 register map. The transport (UTRD/UPIU layout, polling, cache maintenance) follows
// ShengUfs's RootCommands.h, RootQueue.h and hostBringUp.
#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/storage/IOBlockStorageDevice.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include <kern/clock.h>
#include <arm/machine_routines.h>
#include <kern/thread.h>
#include <stdarg.h>
#include <sys/fcntl.h>
#include <sys/vnode.h>
#include <sys/sysctl.h>
#include <sys/random.h>
#include <sys/errno.h>
#include <libkern/crypto/sha2.h>
#include <sys/dirent.h>
#include <sys/proc.h>
extern "C" unsigned int ml_phys_read_word (vm_offset_t);   // s9frame (as Sdm845GpuProbe.cpp declares it)

extern "C" void native_s9_gpu_probe (void);
extern "C" void native_s9_usb_probe (void);   // Sdm845UsbProbe.cpp (s9usbprobe=1)
extern "C" void native_s9_usb_start (void);   // Sdm845Dwc3.cpp (s9usb=1)
extern "C" void native_s9_buttons_start (void);   // Sdm845Buttons.cpp (s9buttons=1)
extern "C" void native_s9_therm_start (void);   // Sdm845Thermal.cpp (on unless s9therm=0)
extern "C" void native_s9_batt_start (void);   // Sdm845Battery.cpp (on unless s9batt=0)
extern "C" void native_s9_wifi_start (void);   // Sdm845Wifi.cpp (s9wifi=<stage>)
#ifdef S9_OWNER_VOLUMES_24B156
extern "C" void native_s9_cam_start (void);    // Sdm845Camera.cpp (s9cam=<stage>)
#endif

// osfmk/arm/preemption_disable.c; its declaration in arm/cpu_data.h is MACH_KERNEL_PRIVATE
extern "C" int get_preemption_level (void);
// patches/xnu/s9-timer-state.patch (bsd/kern/kern_exec.c)
extern "C" void s9_timer_state (const char *when);
extern "C" void enable_developer_mode (void);   // bsd/kern/kern_codesigning.c (s9devmode=1, for debugserver)
extern "C" bool developer_mode_state (void);
extern "C" void s9_lin_get (const char **base, uint32_t *total, uint32_t *cap);   // s9-pmsg-console.patch
extern "C" volatile uint32_t native_legacy_swap_accepted_count __attribute__((weak_import));   // LegacyDisplayProbe.cpp
extern "C" void s9_gic_state (const char *when, int try_group);   // below

namespace {

constexpr uint64_t kHostBase = 0x01d84000;   // ufshc@1d84000; the QMP PHY starts at 0x1d87000
constexpr uint64_t kHostSize = 0x1000;
constexpr uint64_t kSmmuBase = 0x15000000;   // apps_smmu, MMU-500
constexpr uint64_t kSmmuSize = 0x80000;
constexpr uint64_t kGccBase = 0x00100000;    // GCC, for its UFS_PHY branches (mainline gcc-sdm845.c)
constexpr uint64_t kGccSize = 0x83000;
constexpr uint64_t kGicdBase = 0x17a00000;   // GIC-600 distributor (sdm845.dtsi intc@17a00000)
constexpr uint64_t kGicdSize = 0x10000;
constexpr uint32_t kStream = 0x100, kStreamMask = 0xf;
// DMA memory below 4 GiB, outside XNU's window (which is all above 4 GiB), reserved by S9Log
// (UFS_DMA). A request list above 4 GiB never completed a NOP (m3-rd2).
constexpr uint64_t kDmaBase = 0xaa100000, kDmaSize = 0x100000;

// One request slot: UTRD at 0, UCD at 4096 (command UPIU at +0, response at +512, PRDT at
// +1024), data from 8192, up to 128 KiB per command (ShengUfs's RootTransportLayout.h).
constexpr uint32_t kUcd = 4096, kRsp = 512, kPrdt = 1024, kData = 8192, kDataMax = 131072;
constexpr uint32_t kDmaBytes = kData + kDataMax;
static_assert (kDmaBytes <= kDmaSize, "the request slot fits the reserved DMA memory");
// Queued reads (HANDOFF "Boot speed"): slots 1 to kQSlots, each a UCD and up to kQData of data, after slot 0's data. A read
// of at most kQData takes a free slot and runs beside the others (and beside slot 0's), so the boot's many 4 KiB page-ins
// don't wait on one lock. Slot s's UTRD is the request list's entry s; its task tag is s. On unless s9ufsq=0.
constexpr uint32_t kQSlots = 7, kQData = 65536, kQBase = kDmaBytes, kQStride = 4096 + kQData;
constexpr uint32_t kQEnd = kQBase + kQSlots * kQStride;
static_assert (kQEnd <= kDmaSize, "the queued slots fit the reserved DMA memory");
constexpr uint32_t kFatal = 0x71880;         // IS: ULLS, DFES, UTPES, HCFES, SBFES, CEFES

// UFSHCI registers
enum : unsigned {
  CAP = 0x00, VER = 0x08, AHIT = 0x18, IS = 0x20, IE = 0x24, HCS = 0x30, HCE = 0x34,
  UTRLBA = 0x50, UTRLBAU = 0x54, UTRLDBR = 0x58, UTRLRSR = 0x60, UTMRLDBR = 0x78,
};

struct Host {
  IOMemoryMap *hcMap = nullptr, *smmuMap = nullptr, *dmaMap = nullptr, *gicdMap = nullptr;
  // s9ufscache=1: the data area again, write-back cacheable, only ever read (copied out of after an invalidate), so it
  // holds no dirty line that could land on DMA data. m3-ufsperf1: copying out of the write-combined map took 56 ms a MiB.
  IOMemoryMap *dataMap = nullptr;
  const uint8_t *data = nullptr;
  uintptr_t hc = 0, smmu = 0, gicd = 0;
  unsigned cbPage = 0;                              // the UFS stream's context bank, as an SMMU offset
  uint8_t *virt = nullptr;
  uint64_t phys = 0;
  bool broken = false;
  bool quiet = false;                               // Sdm845UfsBlock: no line for each command that succeeds
};

Host gHost;
void autoSleep (void);

uint32_t rd (uintptr_t base, unsigned offset)
{
  return *reinterpret_cast<volatile uint32_t *> (base + offset);
}

void wr (uintptr_t base, unsigned offset, uint32_t value)
{
  __asm__ volatile ("dsb sy" ::: "memory");
  *reinterpret_cast<volatile uint32_t *> (base + offset) = value;
  __asm__ volatile ("dsb sy" ::: "memory");
}

void hcWrite (unsigned offset, uint32_t value)
{
  __asm__ volatile ("dsb sy" ::: "memory");
  *reinterpret_cast<volatile uint32_t *> (gHost.hc + offset) = value;
  __asm__ volatile ("dsb sy" ::: "memory");
}

void cacheClean (const void *start, size_t length)
{
  uintptr_t address = reinterpret_cast<uintptr_t> (start) & ~uintptr_t (63);
  for (uintptr_t end = reinterpret_cast<uintptr_t> (start) + length; address < end; address += 64) {
    __asm__ volatile ("dc civac, %0" :: "r" (address) : "memory");
  }
  __asm__ volatile ("dsb sy" ::: "memory");
}

void cacheInvalidate (const void *start, size_t length)
{
  __asm__ volatile ("dsb sy" ::: "memory");
  uintptr_t address = reinterpret_cast<uintptr_t> (start);
  for (uintptr_t end = address + length; address < end; address += 64) {
    __asm__ volatile ("dc ivac, %0" :: "r" (address) : "memory");
  }
  __asm__ volatile ("dsb sy" ::: "memory");
}

uintptr_t mapPhys (uint64_t phys, uint64_t length, IOMemoryMap **keep)
{
  IODeviceMemory *memory = IODeviceMemory::withRange (phys, length);
  if (!memory) return 0;
  *keep = memory->map (kIOMapInhibitCache);
  memory->release ();
  return *keep ? (*keep)->getVirtualAddress () : 0;
}

bool waitFor (unsigned offset, uint32_t mask, uint32_t value, uint32_t ms)
{
  uint64_t deadline;
  clock_interval_to_deadline (ms, kMillisecondScale, &deadline);
  do {
    if ((rd (gHost.hc, offset) & mask) == value) return true;
    IODelay (10);
  } while (mach_absolute_time () < deadline);
  return false;
}

uint32_t be32 (const uint8_t *at)
{
  return (uint32_t (at[0]) << 24) | (uint32_t (at[1]) << 16) | (uint32_t (at[2]) << 8) | at[3];
}

uint32_t le32 (const uint8_t *at)
{
  return uint32_t (at[0]) | (uint32_t (at[1]) << 8) | (uint32_t (at[2]) << 16) | (uint32_t (at[3]) << 24);
}

uint64_t le64 (const uint8_t *at)
{
  return uint64_t (le32 (at)) | (uint64_t (le32 (at + 4)) << 32);
}

// The SMMU's global fault and the UFS context bank's fault registers (ARM SMMUv2: sGFAR 0x40,
// sGFSR 0x48, sGFSYNR0/1 0x50/0x54; a bank's FSR 0x58, FAR 0x60, FSYNR0 0x68), the host's status,
// and every pending or active interrupt the GIC distributor shows. Reads only.
void faults (const char *what, const char *when)
{
  uintptr_t cb = gHost.smmu + gHost.cbPage;
  IOLog ("s9ufs: %s: %s: sgfsr %x sgfsynr %x:%x sgfar %x:%x cb fsr %x far %x:%x fsynr0 %x is %x hcs %x db %x\n",
         what, when, rd (gHost.smmu, 0x48), rd (gHost.smmu, 0x50), rd (gHost.smmu, 0x54), rd (gHost.smmu, 0x44),
         rd (gHost.smmu, 0x40), rd (cb, 0x58), rd (cb, 0x64), rd (cb, 0x60), rd (cb, 0x68), rd (gHost.hc, IS),
         rd (gHost.hc, HCS), rd (gHost.hc, UTRLDBR));
  if (!gHost.gicd) return;
  unsigned words = (rd (gHost.gicd, 0x4) & 0x1f) + 1;  // GICD_TYPER.ITLinesNumber
  for (unsigned n = 1; n < words; n++) {               // SPIs (word 0 is SGIs and PPIs)
    uint32_t pending = rd (gHost.gicd, 0x200 + 4 * n), active = rd (gHost.gicd, 0x300 + 4 * n);
    uint32_t enabled = rd (gHost.gicd, 0x100 + 4 * n);
    if (pending || active) {
      IOLog ("s9ufs: %s: %s: gic irq %u-%u pending %x active %x enabled %x\n", what, when, 32 * n, 32 * n + 31,
             pending, active, enabled);
    }
  }
}

// s9ufsperf=1 (mediaMain): commands, ticks from doorbell to completion, polls, and copy ticks. m3-root8: about
// 8.5 ms per 128 KiB command (15 MiB/s), far above what UFS takes. s9ufsspin=1 polls with YIELD instead of IODelay (2),
// which may sleep on the timer each time.
volatile uint64_t gCmds, gCmdTicks, gCmdPolls, gCopyTicks, gCopyBytes;
volatile uint64_t gLate;   // commands found complete only after their deadline (see submit)
int gSpin = -1;

// Slot 0 with the UPIU already at kUcd. direction: 0 none, 2 device to host. Polls the doorbell and
// the OCS; any timeout or fatal status ends the probe (no reset or retry: the host may still own
// the buffer).
bool submit (uint32_t direction, uint32_t bytes, uint32_t timeoutUs, const char *what)
{
  if (gHost.broken) return false;
  if ((rd (gHost.hc, UTRLDBR) & 1) || (rd (gHost.hc, IS) & kFatal)) {
    IOLog ("s9ufs: %s: busy or fatal before submit (db %x is %x)\n", what, rd (gHost.hc, UTRLDBR), rd (gHost.hc, IS));
    gHost.broken = true;
    return false;
  }
  uint32_t *utrd = reinterpret_cast<uint32_t *> (gHost.virt);
  uint64_t ucd = gHost.phys + kUcd;
  for (unsigned i = 0; i < 8; i++) utrd[i] = 0;
  utrd[0] = 0x10000000U | (direction << 25);       // CT = UFS storage, no interrupt, no crypto
  utrd[2] = 0x0f;                                   // OCS: invalid until the host completes it
  utrd[4] = uint32_t (ucd);
  utrd[5] = uint32_t (ucd >> 32);
  utrd[6] = (512U >> 2) | ((kRsp >> 2) << 16);      // response length and offset, in dwords
  utrd[7] = (bytes ? 1U : 0U) | ((kPrdt >> 2) << 16);
  if (bytes) {
    uint64_t data = gHost.phys + kData;
    uint32_t *prd = reinterpret_cast<uint32_t *> (gHost.virt + kUcd + kPrdt);
    prd[0] = uint32_t (data);
    prd[1] = uint32_t (data >> 32);
    prd[2] = 0;
    prd[3] = bytes - 1;
  }
  cacheClean (gHost.virt, kData + bytes);
  hcWrite (IS, 1);
  // Interrupts stay on: the stops in m3-ufs1/2 were XNU's timer, which never fired (IODelay sleeps on
  // it), fixed by scripts/patch-armcpu-sdm845.py. m3-ufs3 ran each poll with interrupts off.
  uint64_t deadline;
  clock_interval_to_deadline (timeoutUs, kMicrosecondScale, &deadline);
  if (!gHost.quiet) IOLog ("s9ufs: %s: ring (utrd %llx)\n", what, gHost.phys);
  if (gSpin < 0) {
    int spin = 0;
    gSpin = PE_parse_boot_argn ("s9ufsspin", &spin, sizeof (spin)) && spin;
  }
  const uint64_t rung = mach_absolute_time ();
  hcWrite (UTRLDBR, 1);
  uint32_t ocs = 0x0f, is = 0;
  unsigned polls = 0;
  for (;;) {
    uint32_t db = rd (gHost.hc, UTRLDBR);
    is |= rd (gHost.hc, IS);
    if (is & kFatal) break;
    if (!(db & 1)) {
      cacheInvalidate (gHost.virt, 64);
      ocs = utrd[2] & 0xff;
      if (ocs != 0x0f) break;
    }
    if (mach_absolute_time () >= deadline) {
      // One last look (m4-ios27-root58): a poller that lost its CPU for longer than the timeout (the SMP boots before
      // s9ipipoll left a preempted thread unwoken for ~1 s) finds the command done only after the deadline.
      if (!(is & kFatal) && !(rd (gHost.hc, UTRLDBR) & 1)) {
        cacheInvalidate (gHost.virt, 64);
        ocs = reinterpret_cast<volatile uint32_t *> (utrd)[2] & 0xff;
        if (ocs != 0x0f) {
          gLate = gLate + 1;
          IOLog ("s9ufs: %s: done, seen only after the deadline (%u polls, late %llu)\n", what, polls, gLate);
        }
      }
      break;
    }
    polls++;
    if (gSpin) {
      for (int i = 0; i < 32; i++) __asm__ volatile ("yield");
    } else {
      IODelay (2);
    }
  }
  gCmds = gCmds + 1;
  gCmdTicks = gCmdTicks + (mach_absolute_time () - rung);
  gCmdPolls = gCmdPolls + polls;
  if (!gHost.quiet || ocs) IOLog ("s9ufs: %s: done after %u polls, ocs %x\n", what, polls, ocs);
  if (ocs != 0) {
    IOLog ("s9ufs: %s: ocs %x is %x db %x\n", what, ocs, is, rd (gHost.hc, UTRLDBR));
    faults (what, "failed");
    gHost.broken = true;
    return false;
  }
  cacheInvalidate (gHost.virt, kData + bytes);
  return true;
}

void clearUcd (void)
{
  bzero (gHost.virt + kUcd, kPrdt + 16);
}

bool nop (void)
{
  clearUcd ();
  gHost.virt[kUcd + 3] = 1;                         // task tag
  if (!submit (0, 0, 200000, "NOP OUT")) return false;
  const uint8_t *rsp = gHost.virt + kUcd + kRsp;
  IOLog ("s9ufs: NOP IN: type %x tag %x response %x\n", rsp[0], rsp[3], rsp[6]);
  return rsp[0] == 0x20 && rsp[3] == 1 && rsp[6] == 0;
}

bool queryAttribute (uint8_t idn, uint32_t *value)
{
  clearUcd ();
  uint8_t *ucd = gHost.virt + kUcd;
  ucd[0] = 0x16;                                    // QUERY REQUEST
  ucd[3] = 1;
  ucd[5] = 0x01;                                    // standard read request
  ucd[12] = 0x03;                                   // READ ATTRIBUTE
  ucd[13] = idn;
  if (!submit (0, 0, 200000, "query")) return false;
  const uint8_t *rsp = ucd + kRsp;
  if (rsp[0] != 0x36 || rsp[6] != 0) {
    IOLog ("s9ufs: query %x: type %x response %x\n", idn, rsp[0], rsp[6]);
    return false;
  }
  *value = be32 (rsp + 20);
  return true;
}

// A SCSI command to `lun`, data (if any) from the device, or to it with write. Returns the SCSI status (0 good) or -1.
int scsi (uint8_t lun, const uint8_t *cdb, unsigned length, uint32_t bytes, uint32_t timeoutUs, const char *what,
          bool write = false)
{
  clearUcd ();
  uint8_t *ucd = gHost.virt + kUcd;
  ucd[0] = 0x01;                                    // COMMAND UPIU
  ucd[1] = bytes ? (write ? 0x20 : 0x40) : 0x00;    // W or R
  ucd[2] = lun;
  ucd[12] = uint8_t (bytes >> 24);
  ucd[13] = uint8_t (bytes >> 16);
  ucd[14] = uint8_t (bytes >> 8);
  ucd[15] = uint8_t (bytes);
  for (unsigned i = 0; i < length; i++) ucd[16 + i] = cdb[i];
  if (!submit (bytes ? (write ? 1 : 2) : 0, bytes, timeoutUs, what)) return -1;   // UTRD DD: 1 to the device, 2 from it
  const uint8_t *rsp = ucd + kRsp;
  if (rsp[0] != 0x21) {
    IOLog ("s9ufs: %s: response type %x\n", what, rsp[0]);
    return -1;
  }
  int status = rsp[7];
  if (status) {
    // Fixed-format sense data after the 32-byte header and its 2-byte length
    const uint8_t *sense = rsp + 34;
    IOLog ("s9ufs: %s: SCSI status %x response %x sense key %x asc %x ascq %x\n", what, status, rsp[6],
           sense[2] & 15, sense[12], sense[13]);
  }
  return status;
}

bool read4k (uint32_t lba, uint32_t blocks)
{
  uint8_t cdb[10] = { 0x28, 0, uint8_t (lba >> 24), uint8_t (lba >> 16), uint8_t (lba >> 8), uint8_t (lba),
                      0, uint8_t (blocks >> 8), uint8_t (blocks), 0 };
  return scsi (0, cdb, 10, blocks * 4096, 1000000, "READ(10)") == 0;
}

// The persistent Data partition (s9datapart=1, GPT entry "unixnu-data", typed APFS): the only blocks this driver
// writes. LUN 0's device serves zeros there, so APFS finds that container once, on the Data device. 0 when unused.
uint64_t gPartFirst, gPartEnd;
// The root partition (s9rootwrite=1, GPT entry "unixnu", typed APFS): iOS 27's APFS writes the root container while it
// mounts it (m4-ios27-ufs6: kIOReturnLockedWrite, then a panic in buf_brelse), which iPadOS 17's never did. LUN 0 is then
// writable inside this range only; every other block of LUN 0 stays read only. 0 when unused.
uint64_t gRootFirst, gRootEnd;
volatile uint64_t gRootWrites;   // blocks written there, for the log
// s9rootwrite=2: the same writable root partition, and the owner root still accepted. iOS 27's launchd mounts the Data volume
// from the root's own container ("mount -P 2": APFSContainerGetBootDevice, then APFSVolumeRoleFind 0x40; m4-ios27-root18), so a
// kept Data volume there needs #30 written at every boot. The acceptance then rests on less: the volume's UUID and partition, and
// the System volume mounted read only (offline-owner-systemos-mount.patch checks MNT_RDONLY), not on LUN 0 being unwritable.
bool gRootKeepAuth;
// s9datalog=1 without s9datapart=1 (the iOS 27 runs, m4-ios27-root42): only the log area, the last 16 MiB of "unixnu-data", is
// writable, under LUN 0's lock, and the partition is not published, so nothing else of #32 (21H461's Data container) is
// written or offered to APFS. 0 when unused.
uint64_t gLogOnlyFirst, gLogOnlyEnd;
IOLock *gLogLock;
// The reboot request's block (2026-11-28, approved by the user): the last 4 KiB of GPT entry "misc" (#8, 1 MiB; Android uses
// only its block 8, its AOSP slots end at 64 KiB). dev-ssh.sh --reboot ios|menu|ENTRY writes S9Log's 64-byte mailbox there as
// well as in DRAM, since a run ends with the watchdog's bite, a power-off reset that loses DRAM (m4-ios27-b-rb). This one block
// is the only one of misc this driver writes; 0 when misc isn't found. gLun0Lock is LUN 0's lock, for writes off its I/O path.
uint64_t gMiscReq;
IOLock *gLun0Lock;

bool writeAllowed (uint64_t lba, uint64_t blocks)
{
  const uint64_t last = lba + blocks - 1;
  return blocks && ((gPartEnd && lba >= gPartFirst && last <= gPartEnd) || (gRootEnd && lba >= gRootFirst && last <= gRootEnd) ||
                    (gLogOnlyEnd && lba >= gLogOnlyFirst && last <= gLogOnlyEnd) || (gMiscReq && lba == gMiscReq && blocks == 1));
}

// WRITE(10) of the data area to LUN 0, inside the Data partition or the root partition only
bool write4k (uint32_t lba, uint32_t blocks)
{
  if (!writeAllowed (lba, blocks)) {
    IOLog ("s9ufs: WRITE(10) of %u blocks at %u refused: outside the Data and root partitions\n", blocks, lba);
    return false;
  }
  uint8_t cdb[10] = { 0x2a, 0, uint8_t (lba >> 24), uint8_t (lba >> 16), uint8_t (lba >> 8), uint8_t (lba),
                      0, uint8_t (blocks >> 8), uint8_t (blocks), 0 };
  return scsi (0, cdb, 10, blocks * 4096, 2000000, "WRITE(10)", true) == 0;
}

// SYNCHRONIZE CACHE(10) of all of LUN 0: what APFS's barriers ask for
bool syncCache (void)
{
  uint8_t cdb[10] = { 0x35 };
  return scsi (0, cdb, 10, 0, 5000000, "SYNCHRONIZE CACHE(10)") == 0;
}

// Queued reads: the free slots as a mask (bit s for slot s), and a sleep for a slot when all are busy
IOLock *gQLock;
uint32_t gQFree;
int gQOn = -1;
volatile uint64_t gQReads, gQWaits;

bool queueOn (void)
{
  if (gQOn < 0) {
    int q = 1;
    PE_parse_boot_argn ("s9ufsq", &q, sizeof (q));
    // s9ufsperf=3 is the old driver's timeline: no queue
    int perf = 0;
    if (PE_parse_boot_argn ("s9ufsperf", &perf, sizeof (perf)) && perf == 3) q = 0;
    gQOn = q && gHost.data && (gQLock = IOLockAlloc ()) != nullptr;
    gQFree = ((1U << (kQSlots + 1)) - 1) & ~1U;
    IOLog ("s9ufs: queued reads %s (%u slots of %u KiB)\n", gQOn ? "on" : "off", kQSlots, kQData >> 10);
  }
  return gQOn > 0;
}

unsigned qTake (void)
{
  IOLockLock (gQLock);
  while (!gQFree) {
    gQWaits = gQWaits + 1;
    IOLockSleep (gQLock, &gQFree, THREAD_UNINT);
  }
  const unsigned slot = unsigned (__builtin_ctz (gQFree));
  gQFree &= ~(1U << slot);
  IOLockUnlock (gQLock);
  return slot;
}

void qGive (unsigned slot)
{
  IOLockLock (gQLock);
  gQFree |= 1U << slot;
  IOLockWakeup (gQLock, &gQFree, true);
  IOLockUnlock (gQLock);
}

// READ(10) of `blocks` (at most kQData / 4096) at `lba` on LUN 0 in a slot of its own, copied into `buffer` at `offset`.
// Polls only its own doorbell bit and OCS. Any failure stops the driver, as slot 0's does.
bool queuedRead (uint32_t lba, uint32_t blocks, IOMemoryDescriptor *buffer, uint64_t offset)
{
  if (gHost.broken || !blocks || blocks * 4096 > kQData) return false;
  const unsigned slot = qTake ();
  const uint32_t bytes = blocks * 4096;
  const uint32_t ucdOffset = kQBase + (slot - 1) * kQStride, dataOffset = ucdOffset + 4096;
  uint8_t *ucd = gHost.virt + ucdOffset;
  bzero (ucd, kPrdt + 16);
  ucd[0] = 0x01;                                    // COMMAND UPIU, read, LUN 0
  ucd[1] = 0x40;
  ucd[3] = uint8_t (slot);                          // task tag
  ucd[12] = uint8_t (bytes >> 24);
  ucd[13] = uint8_t (bytes >> 16);
  ucd[14] = uint8_t (bytes >> 8);
  ucd[15] = uint8_t (bytes);
  const uint8_t cdb[10] = { 0x28, 0, uint8_t (lba >> 24), uint8_t (lba >> 16), uint8_t (lba >> 8), uint8_t (lba),
                            0, uint8_t (blocks >> 8), uint8_t (blocks), 0 };
  for (unsigned i = 0; i < 10; i++) ucd[16 + i] = cdb[i];
  const uint64_t ucdPhys = gHost.phys + ucdOffset, dataPhys = gHost.phys + dataOffset;
  uint32_t *prd = reinterpret_cast<uint32_t *> (ucd + kPrdt);
  prd[0] = uint32_t (dataPhys);
  prd[1] = uint32_t (dataPhys >> 32);
  prd[2] = 0;
  prd[3] = bytes - 1;
  volatile uint32_t *utrd = reinterpret_cast<volatile uint32_t *> (gHost.virt + slot * 32);
  utrd[0] = 0x10000000U | (2U << 25);               // UFS storage, device to host, no interrupt
  utrd[1] = 0;
  utrd[2] = 0x0f;                                   // OCS invalid until the host completes it
  utrd[3] = 0;
  utrd[4] = uint32_t (ucdPhys);
  utrd[5] = uint32_t (ucdPhys >> 32);
  utrd[6] = (512U >> 2) | ((kRsp >> 2) << 16);
  utrd[7] = 1U | ((kPrdt >> 2) << 16);
  uint64_t deadline;
  clock_interval_to_deadline (1000000, kMicrosecondScale, &deadline);
  const uint64_t rung = mach_absolute_time ();
  hcWrite (UTRLDBR, 1U << slot);
  uint32_t ocs = 0x0f, is = 0;
  unsigned polls = 0;
  for (;;) {
    is |= rd (gHost.hc, IS);
    if (is & kFatal) break;
    if (!(rd (gHost.hc, UTRLDBR) & (1U << slot))) {
      __asm__ volatile ("dsb sy" ::: "memory");
      ocs = utrd[2] & 0xff;
      if (ocs != 0x0f) break;
    }
    if (mach_absolute_time () >= deadline) {
      // One last look, as submit's (m4-ios27-root58)
      if (!(is & kFatal) && !(rd (gHost.hc, UTRLDBR) & (1U << slot))) {
        __asm__ volatile ("dsb sy" ::: "memory");
        ocs = utrd[2] & 0xff;
        if (ocs != 0x0f) {
          OSAddAtomic64 (1, reinterpret_cast<volatile SInt64 *> (&gLate));
          IOLog ("s9ufs: queued READ(10) slot %u: done, seen only after the deadline (%u polls, late %llu)\n", slot, polls,
                 gLate);
        }
      }
      break;
    }
    polls++;
    for (int i = 0; i < 32; i++) __asm__ volatile ("yield");
  }
  OSAddAtomic64 (1, reinterpret_cast<volatile SInt64 *> (&gCmds));
  OSAddAtomic64 (SInt64 (mach_absolute_time () - rung), reinterpret_cast<volatile SInt64 *> (&gCmdTicks));
  OSAddAtomic64 (polls, reinterpret_cast<volatile SInt64 *> (&gCmdPolls));
  const uint8_t *rsp = ucd + kRsp;
  bool ok = ocs == 0 && rsp[0] == 0x21 && rsp[7] == 0;
  if (!ok) {
    IOLog ("s9ufs: queued READ(10) slot %u lba %u blocks %u: ocs %x is %x db %x response %x status %x\n", slot, lba, blocks,
           ocs, is, rd (gHost.hc, UTRLDBR), rsp[0], rsp[7]);
    faults ("queued READ(10)", "failed");
    gHost.broken = true;
  } else {
    const uint64_t copyStart = mach_absolute_time ();
    const uint8_t *from = gHost.data + (dataOffset - kData);
    cacheInvalidate (from, bytes);
    ok = buffer->writeBytes (offset, from, bytes) == bytes;
    OSAddAtomic64 (SInt64 (mach_absolute_time () - copyStart), reinterpret_cast<volatile SInt64 *> (&gCopyTicks));
    OSAddAtomic64 (bytes, reinterpret_cast<volatile SInt64 *> (&gCopyBytes));
  }
  qGive (slot);
  OSAddAtomic64 (1, reinterpret_cast<volatile SInt64 *> (&gQReads));
  return ok;
}

// Is the UFS stream mapped to a context bank in bypass? Reads only.
bool smmuBypass (void)
{
  gHost.smmu = mapPhys (kSmmuBase, kSmmuSize, &gHost.smmuMap);
  if (!gHost.smmu) {
    IOLog ("s9ufs: no SMMU mapping\n");
    return false;
  }
  uint32_t idr0 = rd (gHost.smmu, 0x20), idr1 = rd (gHost.smmu, 0x24), idr2 = rd (gHost.smmu, 0x28);
  unsigned pages = 1U << (((idr1 >> 28) & 7) + 1), banks = idr1 & 0xff, groups = idr0 & 0xff;
  IOLog ("s9ufs: smmu scr0 %x idr0 %x idr1 %x idr2 %x\n", rd (gHost.smmu, 0), idr0, idr1, idr2);
  if ((idr1 >> 31) || (pages + banks) * 4096 > kSmmuSize) {
    IOLog ("s9ufs: unexpected SMMU geometry\n");
    return false;
  }
  for (unsigned i = 0; i < groups; i++) {
    uint32_t smr = rd (gHost.smmu, 0x800 + 4 * i);
    if (!(smr & 0x80000000U) || (smr & 0x7fff) != kStream || ((smr >> 16) & 0x7fff) != kStreamMask) continue;
    uint32_t s2cr = rd (gHost.smmu, 0xc00 + 4 * i), bank = s2cr & 0xff;
    uint32_t cbar = rd (gHost.smmu, 0x1000 + 4 * bank), cba2r = rd (gHost.smmu, 0x1800 + 4 * bank);
    uint32_t sctlr = rd (gHost.smmu, (pages + bank) * 4096);
    IOLog ("s9ufs: smr%u %x s2cr %x cb%u cbar %x cba2r %x sctlr %x\n", i, smr, s2cr, bank, cbar, cba2r, sctlr);
    gHost.cbPage = (pages + bank) * 4096;
    // Translation context, stage 1 with stage 2 bypass, VA64, and the MMU off: physical addresses
    return ((s2cr >> 16) & 3) == 0 && bank < banks && cbar == 0x10000 && (cba2r & 1) && !(sctlr & 1);
  }
  IOLog ("s9ufs: no SMMU group for stream %x mask %x\n", kStream, kStreamMask);
  return false;
}

// dpu-scanout=2 (with UniXNU's GopFramebuffer direct path): the display engine fetches iOS's surfaces through its own SMMU bank instead of
// the CPU copying them. sheng's ShengUfs NativeUfs.cpp (dpuEnable, native_ufs_dpu_map), for this board's MDP streams (0x880 and 0xc80,
// `iommus = <&apps_smmu 0x880 0x8>, <&apps_smmu 0xc80 0x8>`). m4-noflush1: both stream groups translate through bank 0, and UEFI's
// pipes VIG0/VIG1 fetch the GOP framebuffer at 0x9d400000. Only when the bank is as sheng's was (stage 1 with stage 2 bypass, 64-bit,
// translation off): it gets a stage 1 table keeping 0x80000000-0xffffffff identical (two 1 GiB blocks, so the boot scanout carries on)
// and four 32 MiB windows from 0x10000000 for the surfaces. Undone at once if the bank ignores the table registers or the display's
// fetches fault in the first 50 ms.
}  // namespace
extern "C" volatile uint32_t native_ufs_dpu_state = 0;       // bit 31: on, low bits the bank; 0xdead000n the step that refused
extern "C" volatile uint32_t native_ufs_dpu_check[8] = {};   // TTBR0 low and TCR read back, FSR, FAR low/high, FSYNR0, us watched
namespace {
constexpr uint32_t kDpuWindow = 0x10000000U, kDpuSlots = 4, kDpuSlotBytes = 32U << 20, kDpuSlotTables = kDpuSlotBytes >> 21;
constexpr uint32_t kDpuFaults = 0xc00001feU;
uint64_t *gDpuTables;
uintptr_t gDpuCb;
IOLock *gDpuLock;
void dpuClean (const void *start, size_t length)
{
  for (size_t off = 0; off < length; off += 64)
    __asm__ volatile ("dc civac, %0" :: "r" (static_cast<const uint8_t *> (start) + off) : "memory");
  __asm__ volatile ("dsb sy" ::: "memory");
}
bool dpuTlbFlush (uintptr_t cb)
{
  wr (cb, 0x618, 0); wr (cb, 0x7f0, 0);   // TLBIALL, TLBSYNC
  for (unsigned spin = 0; spin < 100000; ++spin) if (!(rd (cb, 0x7f4) & 1)) return true;
  return false;
}
void dpuEnable (uintptr_t cb, uint32_t bank, uint32_t oldSctlr)
{
  const size_t bytes = (2 + kDpuSlots * kDpuSlotTables) * 4096;
  IOBufferMemoryDescriptor *tables = IOBufferMemoryDescriptor::inTaskWithOptions (
    kernel_task, IOOptionBits (kIODirectionInOut) | IOOptionBits (kIOMemoryPhysicallyContiguous) | IOOptionBits (kIOMemoryMapperNone),
    bytes, 4096);
  gDpuLock = IOLockAlloc ();
  if (!tables || !gDpuLock) { native_ufs_dpu_state = 0xdead0002U; return; }
  uint64_t *l1 = static_cast<uint64_t *> (tables->getBytesNoCopy ());
  const uint64_t pa = tables->getPhysicalSegment (0, nullptr, kIOMemoryMapperNone);
  bzero (l1, bytes);
  // Normal non-cacheable (MAIR attribute 0 = 0x44), access flag, read/write at both levels. One table serves every level (sheng's i564:
  // the walk may start at level 0): [0] points at itself, [2] and [3] are the 1 GiB identity blocks, [128 + t] the windows' level 3 tables.
  const uint64_t attrs = (1ULL << 10) | (1ULL << 6);
  l1[0] = pa | 3;
  l1[2] = 0x80000000ULL | attrs | 1;
  l1[3] = 0xc0000000ULL | attrs | 1;
  for (uint32_t t = 0; t < kDpuSlots * kDpuSlotTables; ++t) l1[(kDpuWindow >> 21) + t] = (pa + (2 + t) * 4096ULL) | 3;
  dpuClean (l1, bytes);
  const uint32_t old[5] = { rd (cb, 0x20), rd (cb, 0x24), rd (cb, 0x10), rd (cb, 0x30), rd (cb, 0x38) };
  wr (cb, 0x20, uint32_t (pa)); wr (cb, 0x24, uint32_t (pa >> 32));
  wr (cb, 0x10, 5U | (7U << 15));             // TCR2: 48-bit output, SEP 7
  wr (cb, 0x30, 32U | (1U << 23));            // T0SZ 32, non-cacheable walks, 4 KiB granule, no TTBR1
  wr (cb, 0x38, 0x44);                        // MAIR attribute 0: normal non-cacheable
  volatile uint32_t *c = native_ufs_dpu_check;
  c[0] = rd (cb, 0x20); c[1] = rd (cb, 0x30); c[2] = rd (cb, 0x58);
  auto undo = [&] (uint32_t why) {
    wr (cb, 0x0, oldSctlr);
    __asm__ volatile ("isb" ::: "memory");
    wr (cb, 0x20, old[0]); wr (cb, 0x24, old[1]); wr (cb, 0x10, old[2]); wr (cb, 0x30, old[3]); wr (cb, 0x38, old[4]);
    const uint32_t fsr = rd (cb, 0x58);
    if (fsr & (1U << 30)) wr (cb, 0x8, 1);    // RESUME: terminate a stalled transaction
    if (fsr & kDpuFaults) wr (cb, 0x58, fsr);
    dpuTlbFlush (cb);
    native_ufs_dpu_state = why;
  };
  if (c[0] != uint32_t (pa) || c[1] != (32U | (1U << 23))) { undo (0xdead0003U); return; }
  if (!dpuTlbFlush (cb)) { undo (0xdead0004U); return; }
  wr (cb, 0x0, 1U | (1U << 5) | (1U << 6));   // SCTLR: M, CFRE, CFIE (a fault terminates, not stalls)
  __asm__ volatile ("isb" ::: "memory");
  uint32_t fsr = 0, us = 0;
  for (; us < 50000; us += 500) {
    fsr = rd (cb, 0x58);
    if (fsr & kDpuFaults) break;
    IODelay (500);
  }
  c[3] = fsr; c[7] = us;
  if (fsr & kDpuFaults) {
    c[4] = rd (cb, 0x60); c[5] = rd (cb, 0x64); c[6] = rd (cb, 0x68);
    undo (0xdead0005U);
    return;
  }
  gDpuTables = l1; gDpuCb = cb;
  native_ufs_dpu_state = 0x80000000U | bank;
}
void dpuSetup (void)
{
  unsigned scanout = 0;
  if (!PE_parse_boot_argn ("dpu-scanout", &scanout, sizeof (scanout)) || !scanout) return;
  const uintptr_t s = gHost.smmu;
  const uint32_t idr0 = rd (s, 0x20), idr1 = rd (s, 0x24);
  const unsigned groups = (idr0 & 255) > 128 ? 128 : (idr0 & 255), banks = idr1 & 255, pages = 1U << (((idr1 >> 28) & 7) + 1);
  int bank = -1;
  uint32_t s2cr = 0;
  for (unsigned i = 0; i < groups; ++i) {
    const uint32_t smr = rd (s, 0x800 + 4 * i);
    if (!(smr & 0x80000000U) || ((smr ^ 0x880U) & 0x7fff & ~((smr >> 16) & 0x7fff))) continue;
    s2cr = rd (s, 0xc00 + 4 * i);
    bank = int (s2cr & 255);
    break;
  }
  if (bank < 0 || unsigned (bank) >= banks || (pages + bank) * 4096 > kSmmuSize) {
    IOLog ("s9dpu: no SMMU group for the display\n");
    native_ufs_dpu_state = 0xdead0001U;
    return;
  }
  const uintptr_t cb = s + (pages + bank) * 4096;
  const uint32_t cbar = rd (s, 0x1000 + 4 * bank), cba2r = rd (s, 0x1800 + 4 * bank), sctlr = rd (cb, 0x0);
  IOLog ("s9dpu: display streams: s2cr %x, bank %d: cbar %x cba2r %x sctlr %x ttbr0 %x:%x tcr %x fsr %x\n", s2cr, bank, cbar, cba2r, sctlr,
         rd (cb, 0x24), rd (cb, 0x20), rd (cb, 0x30), rd (cb, 0x58));
  if (((s2cr >> 16) & 3) != 0 || ((cbar >> 16) & 3) != 1 || !(cba2r & 1) || (sctlr & 1)) {
    IOLog ("s9dpu: the bank isn't stage 1 with stage 2 bypass, 64-bit, translation off: leaving it alone\n");
    native_ufs_dpu_state = 0xdead0001U;
    return;
  }
  dpuEnable (cb, unsigned (bank), sctlr);
  const volatile uint32_t *c = native_ufs_dpu_check;
  IOLog ("s9dpu: stage 1 %s (state %x): ttbr0 %x tcr %x fsr %x after %u us, far %x:%x fsynr0 %x\n",
         (native_ufs_dpu_state >> 31) ? "on" : "refused", native_ufs_dpu_state, c[0], c[1], c[3], c[7], c[5], c[4], c[6]);
}

}  // namespace
// Points slot (0 .. 3) of the display's window at count 4 KiB pages; the slot's address for the display, 0 when translation is off or the
// pages don't fit. The caller makes sure the display isn't fetching from the slot while it changes.
extern "C" uint32_t native_ufs_dpu_map (unsigned slot, const uint64_t *pages, unsigned count)
{
  if (!gDpuTables || slot >= kDpuSlots || count > kDpuSlotBytes / 4096) return 0;
  uint64_t *l3 = gDpuTables + 1024 + size_t (slot) * kDpuSlotTables * 512;
  const uint64_t attrs = (1ULL << 10) | (1ULL << 6);
  for (unsigned i = 0; i < kDpuSlotTables * 512; ++i) {
    if (i < count && (pages[i] & 0xfff)) return 0;
    l3[i] = i < count ? (pages[i] | attrs | 3) : 0;
  }
  dpuClean (l3, kDpuSlotTables * 4096);
  IOLockLock (gDpuLock);
  const bool synced = dpuTlbFlush (gDpuCb);
  IOLockUnlock (gDpuLock);
  return synced ? kDpuWindow + slot * kDpuSlotBytes : 0;
}
// The physical address the display's fetch of iova lands on (the four windows through their level 3 tables, the 1 GiB identity blocks
// as themselves), or 0. LegacyDisplayProbe samples the surface on screen with it (m4-gpu85: with direct scanout the GOP framebuffer
// it sampled was no longer what the panel showed).
extern "C" uint64_t native_ufs_dpu_translate (uint32_t iova)
{
  if (!gDpuTables) return 0;
  if (iova >= 0x80000000U) return iova;
  if (iova < kDpuWindow || iova - kDpuWindow >= kDpuSlots * kDpuSlotBytes) return 0;
  const uint32_t off = iova - kDpuWindow, slot = off / kDpuSlotBytes, page = (off % kDpuSlotBytes) >> 12;
  const uint64_t entry = gDpuTables[1024 + size_t (slot) * kDpuSlotTables * 512 + page];
  return (entry & 3) == 3 ? (entry & 0x0000fffffffff000ULL) | (iova & 0xfff) : 0;
}

// Letterbox (GopFramebuffer's dpu-letterbox-w/-h): iOS draws a surface of another size, here 1668 x 2224 (iPad Pro 10.5", 834 x 1112
// points at 2x), and VIG0/VIG1's QSEED3 scalers fit it to the panel's width, centred, the mixer's border black above and below. As
// mainline msm does on SDM845 (dpu_plane.c _dpu_plane_setup_scaler3/_pixel_ext, dpu_hw_util.c dpu_hw_setup_scaler3, scaler 1.3 at
// VIG + 0xa00): bilinear (filter 3) with no LUT, phase steps src/dst in 2^21 units, preload 4/3, the pixel extension override asking
// for the whole source rectangle. Each pipe takes half the surface (VIG1 from x = width/2) onto half the panel, as UEFI's split does.
// Mode 0 checks the sizes (mdp may be null), mode 1 programs the pipes for the surface, mode 2 puts back what UEFI left (saved at the
// first mode 1). The caller's CTL flush latches it with the address.
// native_ufs_dpu_band: the panel rows the picture takes (first row, rows, panel rows), for the touch mapping (Sdm845TouchProbe.cpp).
extern "C" volatile uint32_t native_ufs_dpu_band[3] = {};
// The size without dpu-letterbox-w/-h. 2026-12-22, the user: the corners cut the picture off, so 100 rows at the top and at the bottom stay
// black, which this OLED panel doesn't light. 2026-12-24 (scale2): 1320 x 2532, 440 x 844 points at 3x, scaled up to 1440 x 2762: 440 is the width
// of the largest iPhones and 844 the height of the iPhone 12, so iOS has a keyboard and a home screen for them. It had none for 480 x 920
// points (1440 x 2760 placed 1:1): the emoji key was half off the screen. dpu-letterbox-w=1440 dpu-letterbox-h=2960 fills the panel.
extern "C" const uint32_t native_ufs_dpu_letterbox_default[2] = { 1320, 2532 };
namespace {
constexpr uint32_t kLbVig[2] = { 0x4000, 0x6000 };
constexpr uint32_t kLbRegs[] = { 0x00, 0x04, 0x08, 0x0c, 0x10,                                   // src size, img size, src xy, out size, out xy
                                 0x100, 0x104, 0x108, 0x110, 0x114, 0x118, 0x120, 0x124, 0x128,  // pixel extension C0, C1C2, C3
                                 0xa04, 0xa0c, 0xa10, 0xa14, 0xa18, 0xa1c, 0xa20, 0xa40, 0xa44, 0xa48,
                                 0xa90, 0xa94, 0xa98, 0xa9c };                                   // scaler: op, phases, preload, sizes
constexpr unsigned kLbCount = sizeof (kLbRegs) / sizeof (kLbRegs[0]);
uint32_t gLbSaved[2][kLbCount];
bool gLbHaveSaved;
uint32_t gLbPanelW, gLbPanelH, gLbDstH, gLbTop;
IOMemoryMap *gLbIntrMap;
uintptr_t gLbIntr;
}  // namespace
extern "C" bool native_ufs_dpu_letterbox (volatile uint32_t *mdp, unsigned mode, uint32_t width, uint32_t height)
{
  if (mode == 0) {
    PE_Video video = {};
    if (PE_current_console (&video) || !video.v_width || !video.v_height || video.v_rotate) return false;
    const uint32_t pw = uint32_t (video.v_width), ph = uint32_t (video.v_height);
    const uint32_t dstH = uint32_t ((uint64_t (height) * pw + width / 2) / width);
    // Fitted by width, on two pipes: even sizes, at most 4x down or up, and room for the picture's height
    if (!width || !height || (width & 1) || (pw & 1) || dstH > ph || width > 4 * pw || 4 * width < pw || height > 4 * dstH ||
        4 * height < dstH) {
      IOLog ("s9lb: %u x %u doesn't fit the %u x %u panel by width\n", width, height, pw, ph);
      return false;
    }
    gLbPanelW = pw; gLbPanelH = ph; gLbDstH = dstH; gLbTop = (ph - dstH) / 2;
    native_ufs_dpu_band[0] = gLbTop; native_ufs_dpu_band[1] = dstH; native_ufs_dpu_band[2] = ph;
    if (!gLbIntr) gLbIntr = mapPhys (0xae01000, 0x1000, &gLbIntrMap);
    IOLog ("s9lb: %u x %u onto %u x %u at row %u of the %u x %u panel (step %#llx)\n", width, height, pw, dstH, gLbTop, pw, ph,
           (uint64_t (width / 2) << 21) / (pw / 2));
    return true;
  }
  if (!mdp || !gLbPanelW) return false;
  auto reg = [mdp] (uint32_t vig, uint32_t off) -> volatile uint32_t & { return mdp[(vig + off) / 4]; };
  if (!gLbHaveSaved) {
    for (unsigned p = 0; p < 2; p++)
      for (unsigned k = 0; k < kLbCount; k++) gLbSaved[p][k] = reg (kLbVig[p], kLbRegs[k]);
    gLbHaveSaved = true;
    IOLog ("s9lb: UEFI's VIG0: size %#x img %#x out %#x at %#x, pe %#x %#x %#x, scaler version %#x op %#x src %#x dst %#x\n",
           gLbSaved[0][0], gLbSaved[0][1], gLbSaved[0][3], gLbSaved[0][4], gLbSaved[0][5], gLbSaved[0][6], gLbSaved[0][7],
           reg (kLbVig[0], 0xa00), gLbSaved[0][14], gLbSaved[0][21], gLbSaved[0][23]);
  }
  if (mode == 2) {
    for (unsigned p = 0; p < 2; p++)
      for (unsigned k = 0; k < kLbCount; k++) reg (kLbVig[p], kLbRegs[k]) = gLbSaved[p][k];
    __asm__ volatile ("dsb sy" ::: "memory");
    return true;
  }
  if (mode != 1) return false;
  const uint32_t srcW = width / 2, dstW = gLbPanelW / 2, dstH = gLbDstH;
  const uint32_t stepX = uint32_t ((uint64_t (srcW) << 21) / dstW), stepY = uint32_t ((uint64_t (height) << 21) / dstH);
  for (unsigned p = 0; p < 2; p++) {
    const uint32_t vig = kLbVig[p];
    reg (vig, 0x00) = (height << 16) | srcW;                      // SRC_SIZE: this pipe's half
    reg (vig, 0x04) = (height << 16) | width;                     // SRC_IMG_SIZE: the whole surface
    reg (vig, 0x08) = p ? srcW : 0;                               // SRC_XY
    reg (vig, 0x0c) = (dstH << 16) | dstW;                        // OUT_SIZE
    reg (vig, 0x10) = (gLbTop << 16) | (p ? dstW : 0);            // OUT_XY
    const uint32_t lr = 0, req = (height << 16) | srcW;           // no extension: the scaler fetches the rectangle itself
    for (uint32_t c = 0x100; c <= 0x120; c += 0x10) { reg (vig, c) = lr; reg (vig, c + 4) = lr; reg (vig, c + 8) = req; }
    reg (vig, 0xa0c) = 0;
    reg (vig, 0xa90) = 0; reg (vig, 0xa94) = 0; reg (vig, 0xa98) = 0; reg (vig, 0xa9c) = 0;
    reg (vig, 0xa10) = stepX; reg (vig, 0xa14) = stepY;           // Y/RGB
    reg (vig, 0xa18) = stepX; reg (vig, 0xa1c) = stepY;           // UV (no subsampling)
    reg (vig, 0xa20) = 4U | (3U << 8) | (4U << 16) | (3U << 24);  // preload
    reg (vig, 0xa40) = (height << 16) | srcW;
    reg (vig, 0xa44) = (height << 16) | srcW;
    reg (vig, 0xa48) = (dstH << 16) | dstW;
    // Enable, bilinear Y/RGB, not DX, alpha on (pixel repeat), blend. At 1:1 (only placed, not scaled) the scaler stays off, as
    // mainline's _dpu_plane_setup_scaler3 leaves it for an RGB source the size of its destination.
    reg (vig, 0xa04) = srcW == dstW && height == dstH ? (1U << 14) | (1U << 10) : 1U | (3U << 16) | (1U << 14) | (1U << 10) | (1U << 31);
  }
  __asm__ volatile ("dsb sy" ::: "memory");
  return true;
}
// The MDP's interrupt status (0x14, raw): bits 24/26/28/30 are INTF 0-3 underruns, 25/27/29/31 their vsyncs. Returns the top byte
// and clears the underrun bits, so each call counts what happened since the last.
extern "C" uint32_t native_ufs_dpu_intr (void)
{
  if (!gLbIntr) return 0xffffffffU;
  const uint32_t status = *reinterpret_cast<volatile uint32_t *> (gLbIntr + 0x14) & 0xff000000U;
  if (status & 0x55000000U) *reinterpret_cast<volatile uint32_t *> (gLbIntr + 0x18) = status & 0x55000000U;
  return status;
}
namespace {

// Adopts the host UEFI left running (steps 1 to 3 above): the number of 4096-byte blocks in LUN 0, or 0.
uint32_t adoptHost (void)
{
  gHost.hc = mapPhys (kHostBase, kHostSize, &gHost.hcMap);
  if (!gHost.hc) {
    IOLog ("s9ufs: no host mapping\n");
    return 0;
  }
  IOLog ("s9ufs: cap %x ver %x is %x ie %x hcs %x hce %x utrl %x:%x db %x rsr %x\n",
         rd (gHost.hc, CAP), rd (gHost.hc, VER), rd (gHost.hc, IS), rd (gHost.hc, IE), rd (gHost.hc, HCS),
         rd (gHost.hc, HCE), rd (gHost.hc, UTRLBAU), rd (gHost.hc, UTRLBA), rd (gHost.hc, UTRLDBR), rd (gHost.hc, UTRLRSR));
  // GCC's UFS branches after ExitBootServices (S9Log reads them before): bit 31 is CLK_OFF
  IOMemoryMap *gccMap = nullptr;
  if (uintptr_t gcc = mapPhys (kGccBase, kGccSize, &gccMap)) {
    IOLog ("s9ufs: gcc gdsc %x axi %x ahb %x unipro %x ice %x aux %x aggre %x txs0 %x rxs0 %x rxs1 %x\n",
           rd (gcc, 0x77004), rd (gcc, 0x7700c), rd (gcc, 0x77010), rd (gcc, 0x77054), rd (gcc, 0x77058),
           rd (gcc, 0x7708c), rd (gcc, 0x82024), rd (gcc, 0x77014), rd (gcc, 0x77018), rd (gcc, 0x770a8));
    gccMap->release ();
  }
  gHost.gicd = mapPhys (kGicdBase, kGicdSize, &gHost.gicdMap);
  if (!smmuBypass ()) {
    IOLog ("s9ufs: UFS stream not in bypass; stopping (this probe doesn't write the SMMU)\n");
    return 0;
  }
  dpuSetup ();

  // Normal non-cacheable (write combined): the host sees each write, and bzero's DC ZVA works
  IODeviceMemory *memory = IODeviceMemory::withRange (kDmaBase, kDmaSize);
  if (memory) {
    gHost.dmaMap = memory->map (kIOMapWriteCombineCache);
    memory->release ();
  }
  if (!gHost.dmaMap) {
    IOLog ("s9ufs: no DMA mapping\n");
    return 0;
  }
  gHost.virt = reinterpret_cast<uint8_t *> (gHost.dmaMap->getVirtualAddress ());
  gHost.phys = kDmaBase;
  IOLog ("s9ufs: dma %llx (reserved by S9Log)\n", gHost.phys);
  bzero (gHost.virt, kQEnd);
  cacheClean (gHost.virt, kQEnd);
  unsigned cached = 0;
  if (PE_parse_boot_argn ("s9ufscache", &cached, sizeof (cached)) && cached) {
    // slot 0's data and the queued slots' (their UCDs too, never read through it)
    IODeviceMemory *area = IODeviceMemory::withRange (kDmaBase + kData, kQEnd - kData);
    if (area) {
      gHost.dataMap = area->map (kIOMapCopybackCache);
      area->release ();
    }
    if (gHost.dataMap) {
      gHost.data = reinterpret_cast<const uint8_t *> (gHost.dataMap->getVirtualAddress ());
      cacheInvalidate (gHost.data, kDataMax);
    }
    IOLog ("s9ufs: cacheable data alias %s\n", gHost.data ? "mapped" : "refused");
  }

  // Take over the request list: UEFI's must be idle
  if (!(rd (gHost.hc, HCE) & 1) || (rd (gHost.hc, HCS) & 0x0f) != 0x0f || rd (gHost.hc, UTRLDBR) ||
      rd (gHost.hc, UTMRLDBR) || (rd (gHost.hc, IS) & kFatal)) {
    IOLog ("s9ufs: host not idle and ready; not taken over\n");
    return 0;
  }
  hcWrite (IE, 0);
  hcWrite (UTRLRSR, 0);
  if (!waitFor (UTRLRSR, 1, 0, 100)) {
    IOLog ("s9ufs: request list didn't stop\n");
    return 0;
  }
  hcWrite (UTRLBA, uint32_t (gHost.phys));
  hcWrite (UTRLBAU, uint32_t (gHost.phys >> 32));
  hcWrite (IS, rd (gHost.hc, IS));
  hcWrite (UTRLRSR, 1);
  if (!waitFor (UTRLRSR, 1, 1, 100) || !waitFor (HCS, 3, 3, 100)) {
    IOLog ("s9ufs: request list didn't start\n");
    return 0;
  }
  IOLog ("s9ufs: request list at %x:%x\n", rd (gHost.hc, UTRLBAU), rd (gHost.hc, UTRLBA));

  if (!nop ()) return 0;
  uint32_t power = 0;
  if (queryAttribute (0x02, &power)) {
    IOLog ("s9ufs: bCurrentPowerMode %x\n", power & 0xff);
  }
  if ((power & 0xff) != 0x11) {
    uint8_t ssu[6] = { 0x1b, 0, 0, 0, 0x10, 0 };    // START STOP UNIT, power condition ACTIVE
    IOLog ("s9ufs: START STOP UNIT: %d\n", scsi (0xd0, ssu, 6, 0, 500000, "START STOP UNIT"));
    IOSleep (50);
  }
  int ready = -1;
  for (unsigned attempt = 0; attempt < 20 && ready != 0 && !gHost.broken; attempt++) {
    uint8_t tur[6] = {};
    ready = scsi (0, tur, 6, 0, 200000, "TEST UNIT READY");
    if (ready) IOSleep (10);
  }
  if (ready) {
    IOLog ("s9ufs: LUN 0 not ready\n");
    return 0;
  }
  uint8_t capacity[10] = { 0x25 };
  if (scsi (0, capacity, 10, 8, 200000, "READ CAPACITY(10)") != 0) return 0;
  uint32_t last = be32 (gHost.virt + kData), block = be32 (gHost.virt + kData + 4);
  IOLog ("s9ufs: LUN 0: last LBA %u, %u-byte blocks (%llu MiB)\n", last, block, (uint64_t (last) + 1) * block >> 20);
  if (block != 4096 || last == 0xffffffffU) return 0;
  autoSleep ();
  return last + 1;
}

// s9ufsah8=<ms> (default 10, 0 off; 2026-12-23): the host puts the link and the storage chip to sleep (hibern8) by itself after that long
// without a command, and wakes them for the next one. UEFI leaves this off. Measured on the battery, screen dark (uw50, twice each way):
// 260 mA without, 137-151 mA with; screen lit (uw51) 508 -> 425 mA. AHIT: bits 9:0 the timer, 12:10 its unit (3: 1 ms); CAP bit 23.
void autoSleep (void)
{
  int ms = 10;
  PE_parse_boot_argn ("s9ufsah8", &ms, sizeof (ms));
  const bool can = rd (gHost.hc, CAP) & (1U << 23);
  if (ms > 0 && can) hcWrite (AHIT, 3U << 10 | uint32_t (ms > 1023 ? 1023 : ms));
  IOLog ("s9ufs: sleep after %d ms idle: %s (ahit %x)\n", ms, !can ? "not supported" : ms > 0 ? "on" : "off", rd (gHost.hc, AHIT));
}

// LUN 0's GPT (step 4 above).
void logGpt (void)
{

  if (!read4k (1, 1)) return;
  const uint8_t *gpt = gHost.virt + kData;
  if (memcmp (gpt, "EFI PART", 8)) {
    IOLog ("s9ufs: no GPT at LBA 1\n");
    return;
  }
  uint64_t entriesLba = le64 (gpt + 72);
  uint32_t count = le32 (gpt + 80), size = le32 (gpt + 84);
  IOLog ("s9ufs: GPT: usable %llu-%llu, %u entries of %u bytes at LBA %llu\n",
         le64 (gpt + 40), le64 (gpt + 48), count, size, entriesLba);
  if (size != 128 || !count || count > 1024 || entriesLba > 0xffffffffULL) return;
  uint32_t blocks = (count * 128 + 4095) / 4096;
  for (uint32_t done = 0; done < blocks; done += kDataMax / 4096) {
    uint32_t chunk = blocks - done < kDataMax / 4096 ? blocks - done : kDataMax / 4096;
    if (!read4k (uint32_t (entriesLba) + done, chunk)) return;
    for (uint32_t i = 0; i < chunk * 32 && done * 32 + i < count; i++) {
      const uint8_t *entry = gHost.virt + kData + i * 128;
      uint64_t first = le64 (entry + 32), end = le64 (entry + 40);
      if (!first && !end) continue;
      char name[37];
      for (unsigned c = 0; c < 36; c++) {
        uint16_t ch = uint16_t (entry[56 + 2 * c] | (entry[57 + 2 * c] << 8));
        name[c] = ch && ch < 0x80 ? char (ch) : (ch ? '?' : '\0');
        if (!ch) break;
      }
      name[36] = '\0';
      IOLog ("s9ufs: part %u %s: %llu-%llu (%llu MiB)\n", done * 32 + i + 1, name, first, end, (end - first + 1) * 4096 >> 20);
    }
  }
  IOLog ("s9ufs: done, LUN 0 read through XNU's own request list\n");
}

// The GPT entry named `want` and typed APFS (7C3457EF-0000-11AA-AA11-00306543ECAC), or of any type with anyType: its first
// and last block.
bool findPartition (const char *want, uint64_t *first, uint64_t *end, bool anyType = false)
{
  static const uint8_t kApfs[16] = { 0xef, 0x57, 0x34, 0x7c, 0x00, 0x00, 0xaa, 0x11, 0xaa, 0x11, 0x00, 0x30, 0x65, 0x43, 0xec, 0xac };
  if (!read4k (1, 1) || memcmp (gHost.virt + kData, "EFI PART", 8)) return false;
  const uint8_t *gpt = gHost.virt + kData;
  uint64_t entriesLba = le64 (gpt + 72);
  uint32_t count = le32 (gpt + 80), size = le32 (gpt + 84);
  if (size != 128 || !count || count > 1024 || entriesLba > 0xffffffffULL) return false;
  uint32_t blocks = (count * 128 + 4095) / 4096;
  bool found = false;
  for (uint32_t done = 0; done < blocks && !found; done += kDataMax / 4096) {
    uint32_t chunk = blocks - done < kDataMax / 4096 ? blocks - done : kDataMax / 4096;
    if (!read4k (uint32_t (entriesLba) + done, chunk)) return false;
    for (uint32_t i = 0; i < chunk * 32 && done * 32 + i < count; i++) {
      const uint8_t *entry = gHost.virt + kData + i * 128;
      char name[37];
      for (unsigned c = 0; c < 36; c++) {
        uint16_t ch = uint16_t (entry[56 + 2 * c] | (entry[57 + 2 * c] << 8));
        name[c] = ch && ch < 0x80 ? char (ch) : (ch ? '?' : '\0');
        if (!ch) break;
      }
      name[36] = '\0';
      if (strcmp (name, want) || (!anyType && memcmp (entry, kApfs, 16))) continue;
      *first = le64 (entry + 32);
      *end = le64 (entry + 40);
      found = *first && *end >= *first;
      break;
    }
  }
  return found;
}

void releaseHost (void)
{
  if (gHost.hc && !gHost.broken && !rd (gHost.hc, UTRLDBR)) {
    hcWrite (UTRLRSR, 0);                           // nothing points the host at the buffer any more
  }
  if (gHost.broken) return;                         // the host may still own the buffer: keep it
  if (gHost.dataMap) { gHost.dataMap->release (); gHost.dataMap = nullptr; gHost.data = nullptr; }
  if (gHost.dmaMap) gHost.dmaMap->release ();
  if (gHost.smmuMap) gHost.smmuMap->release ();
  if (gHost.gicdMap) gHost.gicdMap->release ();
  if (gHost.hcMap) gHost.hcMap->release ();
  gHost = Host ();
}

// The scheduler test (s9sched=1, the xnu-sched entry): do timed waits return? With interrupts on,
// the probe stopped after its doorbell and never logged again (m3-ufs1/2), and these threads all
// went silent within 50 ms (m3-sched1-6). The cause was XNU's timer: ArmCpu took the virtual timer
// as INTID 27, and SDM845's is 19 (scripts/patch-armcpu-sdm845.py), so no timed wait, IODelay
// included (it sleeps when ArmCpu leaves cpu_idle_latency unset), ever returned. Each line carries
// the ms since the test began. The watcher's plain IOLog is left from the os_log question (m3-sched2).
//   match    the matching thread spins 300 ms (IODelay, interrupts on), a line every ~50 ms
//   kthread  a kernel thread, the same
//   sleeper  IOSleep (10) 30 times, a line every 10th wakeup: timer wakeups
//   watcher  IOSleep (100) 20 times, logging everyone's progress
volatile uint64_t gProgress[3];                     // match, kthread, sleeper
uint64_t gTestStart;

uint64_t elapsedMs (void)
{
  uint64_t ns;
  absolutetime_to_nanoseconds (mach_absolute_time () - gTestStart, &ns);
  return ns / NSEC_PER_MSEC;
}

// IOLog. In m3-sched2-6 this printed with interrupts off (console only, no os_log); once the CPU
// is up (gCPUsRunning) XNU asserts on that (m3-sched7), so it's plain IOLog now.
__printflike (1, 2) void slog (const char *format, ...)
{
  va_list ap;
  va_start (ap, format);
  IOLogv (format, ap);
  va_end (ap);
}

void spin (unsigned slot, const char *name, uint32_t ms)
{
  slog ("s9sched: %llu ms: %s: start on cpu %d, interrupts %d, preemption level %d\n", elapsedMs (), name,
        cpu_number (), ml_get_interrupts_enabled (), get_preemption_level ());
  uint64_t step, end, last = mach_absolute_time ();
  nanoseconds_to_absolutetime (50 * NSEC_PER_MSEC, &step);
  clock_interval_to_deadline (ms, kMillisecondScale, &end);
  for (uint64_t now = last; now < end; now = mach_absolute_time ()) {
    IODelay (2);
    gProgress[slot] = gProgress[slot] + 1;
    if (now - last >= step) {
      slog ("s9sched: %llu ms: %s: cpu %d, %llu spins\n", elapsedMs (), name, cpu_number (), gProgress[slot]);
      last = now;
    }
  }
  slog ("s9sched: %llu ms: %s: done, %llu spins\n", elapsedMs (), name, gProgress[slot]);
}

void kthreadMain (void *, wait_result_t)
{
  spin (1, "kthread", 300);
  thread_terminate (current_thread ());
}

void sleeperMain (void *, wait_result_t)
{
  slog ("s9sched: %llu ms: sleeper: start\n", elapsedMs ());
  for (unsigned i = 1; i <= 30; i++) {
    IOSleep (10);
    gProgress[2] = i;
    if (i % 10 == 0) slog ("s9sched: %llu ms: sleeper: wakeup %u\n", elapsedMs (), i);
  }
  thread_terminate (current_thread ());
}

void watcherMain (void *, wait_result_t)
{
  for (unsigned i = 1; i <= 20; i++) {
    IOSleep (100);
    slog ("s9sched: %llu ms: watcher %u: match %llu kthread %llu sleeper %llu\n", elapsedMs (), i, gProgress[0],
          gProgress[1], gProgress[2]);
    if (i == 10) {
      slog ("s9sched: %llu ms: watcher: a plain IOLog next\n", elapsedMs ());
      IOLog ("s9sched: watcher: the plain IOLog\n");
      slog ("s9sched: %llu ms: watcher: the plain IOLog returned\n", elapsedMs ());
    }
  }
  slog ("s9sched: %llu ms: watcher: done\n", elapsedMs ());
  thread_terminate (current_thread ());
}

void schedTest (void)
{
  gTestStart = mach_absolute_time ();
  uint64_t frequency;
  __asm__ volatile ("mrs %0, cntfrq_el0" : "=r" (frequency));
  slog ("s9sched: %u CPUs in the topology, matching thread on cpu %d, cntfrq %llu\n", ml_get_cpu_count (),
        cpu_number (), frequency);
  s9_timer_state ("schedTest");
  s9_gic_state ("schedTest", 0);
  thread_continue_t mains[3] = { watcherMain, kthreadMain, sleeperMain };
  for (thread_continue_t main : mains) {
    thread_t thread;
    if (kernel_thread_start (main, nullptr, &thread) != KERN_SUCCESS) {
      slog ("s9sched: kernel_thread_start failed\n");
      continue;
    }
    thread_deallocate (thread);
  }
  spin (0, "match", 300);
  slog ("s9sched: %llu ms: match: IOSleep (10)\n", elapsedMs ());
  IOSleep (10);
  slog ("s9sched: %llu ms: match: back from IOSleep\n", elapsedMs ());
}

}  // namespace

// The boot CPU's redistributor and CPU interface, for patches/xnu/s9-timer-state.patch: the virtual
// timer fires (CNTV_CTL ISTATUS) and ArmCpu has taken no timer interrupt (m3-sched5). SDM845's GICR
// is at 0x17a60000, 0x20000 a CPU; the boot CPU's frame is the one whose GICR_TYPER affinity is
// MPIDR's. try: set PPI 27's group bit (GICR_IGROUPR0) and read it back, as ArmCpu's write did.
extern "C" void s9_gic_state (const char *when, int try_group)
{
  uint64_t mpidr, isr, hppir, rpr, ctlr;
  __asm__ volatile ("mrs %0, mpidr_el1" : "=r" (mpidr));
  __asm__ volatile ("mrs %0, isr_el1" : "=r" (isr));
  __asm__ volatile ("mrs %0, icc_hppir1_el1" : "=r" (hppir));
  __asm__ volatile ("mrs %0, icc_rpr_el1" : "=r" (rpr));
  __asm__ volatile ("mrs %0, icc_ctlr_el1" : "=r" (ctlr));
  IOLog ("s9gic: %s: isr_el1 %llx hppir1 %llx rpr %llx icc_ctlr %llx mpidr %llx\n", when, isr, hppir, rpr, ctlr, mpidr);
  IOMemoryMap *map = nullptr;
  uintptr_t frames = mapPhys (0x17a60000, 0x100000, &map);
  if (!frames) {
    IOLog ("s9gic: %s: no GICR mapping\n", when);
    return;
  }
  uint32_t target = static_cast<uint32_t> ((mpidr & 0xffffff) | ((mpidr >> 8) & 0xff000000));
  for (uintptr_t offset = 0; offset + 0x20000 <= 0x100000; offset += 0x20000) {
    uint64_t typer = *reinterpret_cast<volatile uint64_t *> (frames + offset + 8);
    if (uint32_t (typer >> 32) != target) continue;
    uintptr_t sgi = frames + offset + 0x10000;
    IOLog ("s9gic: %s: gicr +%lx typer %llx waker %x igroupr0 %x igrpmodr0 %x isenabler0 %x ispendr0 %x isactiver0 %x prio24-27 %x\n",
           when, offset, typer, rd (frames + offset, 0x14), rd (sgi, 0x80), rd (sgi, 0xd00), rd (sgi, 0x100), rd (sgi, 0x200),
           rd (sgi, 0x300), rd (sgi, 0x418));
    if (try_group) {
      *reinterpret_cast<volatile uint32_t *> (sgi + 0x80) = rd (sgi, 0x80) | (1U << 27);
      __asm__ volatile ("dsb sy" ::: "memory");
      IOLog ("s9gic: %s: igroupr0 after setting bit 27: %x\n", when, rd (sgi, 0x80));
    }
    map->release ();
    return;
  }
  IOLog ("s9gic: %s: no GICR frame for affinity %x\n", when, target);
  map->release ();
}

class Sdm845UfsProbe : public IOService {
  OSDeclareDefaultStructors (Sdm845UfsProbe)
public:
  bool start (IOService *provider) override;
};

OSDefineMetaClassAndStructors (Sdm845UfsProbe, IOService)

bool Sdm845UfsProbe::start (IOService *provider)
{
  int enabled = 0, sched = 0;
  if (PE_parse_boot_argn ("s9sched", &sched, sizeof (sched)) && sched) schedTest ();
  if (!PE_parse_boot_argn ("s9ufs", &enabled, sizeof (enabled)) || !enabled) return false;
  if (!IOService::start (provider)) return false;
  IOLog ("s9ufs: probe start\n");
  if (adoptHost ()) logGpt ();
  releaseHost ();
  return false;
}

// Sdm845UfsBlock: LUN 0 as a read-only block device (s9ufsblock=1). It adopts the host as the probe
// does (adoptHost), then serves reads through the same single request slot: READ(10) into the
// reserved DMA memory, copied out to the caller, at most kDataMax a command. Writes are refused, and
// the device reports itself write-protected, so nothing above it writes either. iOS's own
// IOStorageFamily does the rest: IOBlockStorageDriver publishes the disk's IOMedia, and
// IOGUIDPartitionScheme its partitions.
//
// The class derives from iOS's IOBlockStorageDevice, in the IOStorageFamily kext, through
// scripts/build-sdm845-ufs-block-bindings.py: that binds its base constructor, destructor,
// metaclass and inherited methods to their addresses in this board's prelinked kernel, found by
// scripts/audit-sdm845-storage.py. UniXNU's audit confirms the metaclass sizes in a live QEMU
// boot; start () checks them here before anything else. The personality (s9-ufs-probe-
// personality.patch) matches IOResources once IOBSD is up, after the kexts.
class Sdm845UfsBlock : public IOBlockStorageDevice {
  OSDeclareDefaultStructors (Sdm845UfsBlock)
  IOLock *gate = nullptr;
  uint64_t blocks = 0;                              // LUN 0, 4096-byte blocks
  uint8_t *ram = nullptr;                           // the Data instance: the payload's RAMDisk, writable
  uint64_t base = 0;                                // the Data instance on UFS: the partition's first block
  bool part = false;
public:
  bool start (IOService *provider) override;
  bool startRam (IOService *provider, uint8_t *memory, uint64_t count);
  bool startPart (IOService *provider, IOLock *lun0, uint64_t first, uint64_t count);
  bool isRam () const { return ram != nullptr; }
  bool isData () const { return ram != nullptr || part; }
  IOLock *lock () const { return gate; }
  IOReturn doEjectMedia () override { return kIOReturnUnsupported; }
  IOReturn doFormatMedia (UInt64) override { return kIOReturnUnsupported; }
  UInt32 doGetFormatCapacities (UInt64 *, UInt32) const override { return 0; }
  char *getVendorString () override { return const_cast<char *> ("Samsung"); }
  char *getProductString () override
  {
    return const_cast<char *> (ram ? "S9+ Data RAM disk" : part ? "S9+ UFS unixnu-data" : "S9+ UFS LUN 0");
  }
  char *getRevisionString () override { return const_cast<char *> ("1.0"); }
  char *getAdditionalDeviceInfoString () override
  {
    return const_cast<char *> (ram ? "the payload's RAMDisk, writable, lost at reset"
                               : part ? "LUN 0's unixnu-data partition, writable, kept"
                                      : "read only, through UEFI's host setup");
  }
  IOReturn reportBlockSize (UInt64 *value) override { *value = 4096; return kIOReturnSuccess; }
  IOReturn reportEjectability (bool *value) override { *value = false; return kIOReturnSuccess; }
  IOReturn reportMaxValidBlock (UInt64 *value) override { *value = blocks - 1; return kIOReturnSuccess; }
  IOReturn reportMediaState (bool *present, bool *changed) override
  {
    *present = blocks != 0;
    if (changed) *changed = false;
    return kIOReturnSuccess;
  }
  IOReturn reportRemovability (bool *value) override { *value = false; return kIOReturnSuccess; }
  // LUN 0 is writable with s9rootwrite (doAsyncReadWrite and write4k still refuse every write outside #30)
  IOReturn reportWriteProtection (bool *value) override { *value = !isData () && !gRootEnd; return kIOReturnSuccess; }
  IOReturn doAsyncReadWrite (IOMemoryDescriptor *buffer, UInt64 block, UInt64 count, IOStorageAttributes *,
                             IOStorageCompletion *completion) override;
  // m3-data2: the base class answers unsupported, and APFS's transaction flush (sync/barrier) then fails every write
  // with 45. The RAM and read-only instances complete each request before returning it, so there is nothing to flush;
  // the UFS Data instance asks the device to write its cache out.
  IOReturn doSynchronize (UInt64, UInt64, IOStorageSynchronizeOptions) override;
};

OSDefineMetaClassAndStructors (Sdm845UfsBlock, IOBlockStorageDevice)

namespace {

// Read counters for the exec-log=2 trace (mediaMain): requests, 4 KiB blocks, failures, callers waiting for the
// gate, the last request, and when the one in progress began (0 when idle)
volatile uint64_t gReads, gReadBlocks, gReadLastBlock, gReadLastCount, gReadBusySince;
// s9ufsperf: ticks LUN 0's reads held the lock (busy time; the rest of the wall time no read was being served), and
// the reads by size: 1 block, 2-8, 9-32, 33 or more
volatile uint64_t gReadHeldTicks, gReadSizes[4];
// The kernel's 4K code-signature cache (native-4k-signature-hash-cache.patch, s9-cs-native4k-parallel.patch): ticks reading and
// hashing (summed over its workers), wall ticks, bytes, and how many workers it may use
extern "C" uint64_t cs_native4k_read_ticks, cs_native4k_hash_ticks, cs_native4k_bytes, cs_native4k_wall_ticks;
extern "C" int cs_native4k_workers;

// One read's counters (atomic: queued reads run side by side). "held" sums each read's time in the driver, so with queued
// reads it can pass 100 % of the wall time. The Data disk's reads count here too once they are queued (data = true).
volatile uint64_t gQDataReads;
void countRead (uint64_t count, uint64_t done, uint64_t start, bool data)
{
  OSAddAtomic64 (1, reinterpret_cast<volatile SInt64 *> (&gReads));
  OSAddAtomic64 (SInt64 (done), reinterpret_cast<volatile SInt64 *> (&gReadBlocks));
  const int size = count <= 1 ? 0 : count <= 8 ? 1 : count <= 32 ? 2 : 3;
  OSAddAtomic64 (1, reinterpret_cast<volatile SInt64 *> (&gReadSizes[size]));
  OSAddAtomic64 (SInt64 (mach_absolute_time () - start), reinterpret_cast<volatile SInt64 *> (&gReadHeldTicks));
  if (data) OSAddAtomic64 (1, reinterpret_cast<volatile SInt64 *> (&gQDataReads));
}
volatile uint32_t gReadErrors;
volatile SInt32 gReadWaiters;

// What UniXNU's audit observes in QEMU (audit-storage-interface.py, live_instance_sizes): iOS's
// IOBlockStorageDevice is 0x90 bytes, derived from IOService (0x88). The bindings assume both.
bool storageAbiMatches (void)
{
  // The base through this class's own metaclass: IOBlockStorageDevice::gMetaClass, the one bound import
  // that names it (metaClass, the pointer to it, isn't bound)
  const OSSymbol *name = OSSymbol::withCString ("IOBlockStorageDevice");
  const OSMetaClass *storage = name ? OSMetaClass::getMetaClassWithName (name) : nullptr;
  if (name) name->release ();
  const OSMetaClass *bound = Sdm845UfsBlock::metaClass->getSuperClass ();
  const OSMetaClass *service = IOService::metaClass;
  bool match = storage && storage == bound && storage->getSuperClass () == service && storage->getClassSize () == 0x90 &&
               service->getClassSize () == 0x88;
  IOLog ("s9ufsblock: IOBlockStorageDevice metaclass %p (bound %p), %u bytes, superclass %p (IOService %p, %u bytes): %s\n",
         storage, bound, storage ? storage->getClassSize () : 0, storage ? storage->getSuperClass () : nullptr, service,
         service->getClassSize (), match ? "match" : "MISMATCH");
  return match;
}

// s9ufshash=1: SHA-256 of three partitions, read whole through their raw BSD nodes, so through the
// whole stack (IOMediaBSDClient, IOGUIDPartitionScheme, IOBlockStorageDriver, Sdm845UfsBlock), to
// compare with what Lineage reads (dd | sha256sum). dtbo, boot and recovery: 141 MiB, well inside
// RtLogDxe's watchdog, and none of them change while Lineage runs.
// s9ufshash=2: the same three partitions, found by name, in 16 KiB reads from three threads at once, so through the queued
// slots side by side (the boot's own reads are mostly 4 KiB; HANDOFF "Boot speed").
struct HashJob {
  char node[32];
  const char *name;
  volatile SInt32 *left;
};

void hashOne (const char *node, const char *name, int chunk)
{
  char *buffer = static_cast<char *> (IOMallocData (size_t (chunk)));
  vfs_context_t context = vfs_context_create (nullptr);
  vnode_t vp = nullptr;
  int error = buffer && context ? vnode_open (node, FREAD, 0, 0, &vp, context) : ENOMEM;
  if (error) {
    IOLog ("s9ufsblock: hash %s (%s): open failed, %d\n", node, name, error);
  } else {
    SHA256_CTX sha;
    SHA256_Init (&sha);
    uint64_t start = mach_absolute_time (), bytes = 0;
    for (;;) {
      int resid = 0;
      error = vn_rdwr (UIO_READ, vp, buffer, chunk, off_t (bytes), UIO_SYSSPACE, 0, vfs_context_ucred (context), &resid,
                       vfs_context_proc (context));
      if (error || resid == chunk) break;
      SHA256_Update (&sha, buffer, size_t (chunk - resid));
      bytes += uint64_t (chunk - resid);
      if (resid) break;
    }
    vnode_close (vp, FREAD, context);
    uint8_t digest[32];
    SHA256_Final (digest, &sha);
    char hex[65];
    for (int i = 0; i < 32; i++) snprintf (hex + 2 * i, 3, "%02x", digest[i]);
    uint64_t ns;
    absolutetime_to_nanoseconds (mach_absolute_time () - start, &ns);
    IOLog ("s9ufsblock: hash %s (%s, %d-byte reads): %llu bytes in %llu ms%s, sha256 %s\n", node, name, chunk, bytes,
           ns / 1000000, error ? " (read error)" : "", hex);
  }
  if (context) vfs_context_rele (context);
  if (buffer) IOFreeData (buffer, size_t (chunk));
}

void hashThread (void *arg, wait_result_t)
{
  HashJob *job = static_cast<HashJob *> (arg);
  hashOne (job->node, job->name, 16384);
  OSDecrementAtomic (job->left);
}

void hashPartitionsQueued (void)
{
  static const char *const kNames[] = { "dtbo", "boot", "recovery" };
  static HashJob jobs[3];
  static volatile SInt32 left;
  OSDictionary *matching = IOService::serviceMatching ("IOMedia");
  OSIterator *media = matching ? IOService::getMatchingServices (matching) : nullptr;
  if (matching) matching->release ();
  unsigned found = 0;
  while (OSObject *object = media ? media->getNextObject () : nullptr) {
    IOService *medium = OSDynamicCast (IOService, object);
    OSString *bsd = medium ? OSDynamicCast (OSString, medium->getProperty ("BSD Name")) : nullptr;
    if (!bsd) continue;
    for (unsigned i = 0; i < 3; i++) {
      if (strcmp (medium->getName (), kNames[i]) || jobs[i].name) continue;
      snprintf (jobs[i].node, sizeof (jobs[i].node), "/dev/r%s", bsd->getCStringNoCopy ());
      jobs[i].name = kNames[i];
      jobs[i].left = &left;
      found++;
    }
  }
  if (media) media->release ();
  IOLog ("s9ufsblock: hash: %u of 3 partitions found, three threads, 16 KiB reads\n", found);
  for (unsigned i = 0; i < 3; i++) {
    thread_t thread;
    if (!jobs[i].name) continue;
    OSIncrementAtomic (&left);
    if (kernel_thread_start (hashThread, &jobs[i], &thread) == KERN_SUCCESS) thread_deallocate (thread);
    else OSDecrementAtomic (&left);
  }
  while (left > 0) IOSleep (100);
}

void hashPartitions (void)
{
  static const char *const kNodes[] = { "/dev/rdisk0s19", "/dev/rdisk0s20", "/dev/rdisk0s21" };
  constexpr int kChunk = 1 << 20;
  char *buffer = static_cast<char *> (IOMallocData (kChunk));
  vfs_context_t context = vfs_context_create (nullptr);
  for (const char *node : kNodes) {
    vnode_t vp = nullptr;
    int error = buffer && context ? vnode_open (node, FREAD, 0, 0, &vp, context) : ENOMEM;
    if (error) {
      IOLog ("s9ufsblock: hash %s: open failed, %d\n", node, error);
      continue;
    }
    SHA256_CTX sha;
    SHA256_Init (&sha);
    uint64_t start = mach_absolute_time (), bytes = 0;
    for (;;) {
      int resid = 0;
      error = vn_rdwr (UIO_READ, vp, buffer, kChunk, off_t (bytes), UIO_SYSSPACE, 0, vfs_context_ucred (context), &resid,
                       vfs_context_proc (context));
      if (error || resid == kChunk) break;
      SHA256_Update (&sha, buffer, size_t (kChunk - resid));
      bytes += uint64_t (kChunk - resid);
      if (resid) break;
    }
    vnode_close (vp, FREAD, context);
    uint8_t digest[32];
    SHA256_Final (digest, &sha);
    char hex[65];
    for (int i = 0; i < 32; i++) snprintf (hex + 2 * i, 3, "%02x", digest[i]);
    uint64_t ns;
    absolutetime_to_nanoseconds (mach_absolute_time () - start, &ns);
    IOLog ("s9ufsblock: hash %s: %llu bytes in %llu ms%s, sha256 %s\n", node, bytes, ns / 1000000,
           error ? " (read error)" : "", hex);
  }
  if (context) vfs_context_rele (context);
  if (buffer) IOFreeData (buffer, kChunk);
}

// After registerService (): IOStorageFamily's IOBlockStorageDriver should publish LUN 0's IOMedia, and
// IOGUIDPartitionScheme one IOMedia a partition. This logs them all after 5 s, through registry
// properties only (IOMedia's own methods would be more IOStorageFamily imports to bind).
void mediaMain (void *, wait_result_t)
{
  IOSleep (5000);
  OSDictionary *matching = IOService::serviceMatching ("IOMedia");
  OSIterator *media = matching ? IOService::getMatchingServices (matching) : nullptr;
  if (matching) matching->release ();
  unsigned count = 0;
  while (OSObject *object = media ? media->getNextObject () : nullptr) {
    IOService *medium = OSDynamicCast (IOService, object);
    if (!medium) continue;
    OSString *bsd = OSDynamicCast (OSString, medium->getProperty ("BSD Name"));
    OSString *content = OSDynamicCast (OSString, medium->getProperty ("Content"));
    OSNumber *size = OSDynamicCast (OSNumber, medium->getProperty ("Size"));
    OSBoolean *writable = OSDynamicCast (OSBoolean, medium->getProperty ("Writable"));
    IOLog ("s9ufsblock: media %s: %s, %llu bytes, %s, %s\n", bsd ? bsd->getCStringNoCopy () : "(no BSD name)",
           medium->getName (), size ? size->unsigned64BitValue () : 0, content ? content->getCStringNoCopy () : "(no content)",
           writable == kOSBooleanTrue ? "writable" : "read only");
    ++count;
  }
  if (media) media->release ();
  IOLog ("s9ufsblock: %u media\n", count);
  int hash = 0;
  if (PE_parse_boot_argn ("s9ufshash", &hash, sizeof (hash)) && hash) {
    if (hash == 2) hashPartitionsQueued ();
    else hashPartitions ();
  }
  // exec-log=2 (with s9-dyld-trace.patch): the reads once a second, to tell a read that never completes from
  // none at all while launchd's dyld stops (m3-root5). #31 starts at block 8264448, #30 at 9772800 (2026-11-28).
  int perf = 0;
  if (PE_parse_boot_argn ("s9ufsperf", &perf, sizeof (perf)) && perf) {
    // s9ufsperf=1: every 30 s for 10 minutes. s9ufsperf=2 or 3 (the boot timeline): every 2 s for the first 120 s, then every
    // 30 s, each line stamped with XNU's uptime. "held" is the share of the wall time LUN 0's reads held the lock, so a
    // boot that waits on UFS shows it near 100 %, and one that waits on the CPU (code signing, decompression) well below.
    // s9ufsperf=3 is 2 with the code-signature cache's read on one thread, as before s9-cs-native4k-parallel.patch (set in
    // Sdm845UfsBlock::start, before launchd)
    int wdog = 0;
    PE_parse_boot_argn ("s9wdog", &wdog, sizeof (wdog));
    uint64_t lastCmds = 0, lastTicks = 0, lastPolls = 0, lastCopy = 0, lastBytes = 0, lastBlocks = 0, lastHeld = 0;
    uint64_t lastReads = 0, lastSizes[4] = {}, lastAt = mach_absolute_time ();
    const uint64_t end = wdog > 600 ? 600 : (wdog > 30 ? wdog : 30);
    for (uint64_t t = 0; t < end;) {
      const unsigned step = perf >= 2 && t < 120 ? 2 : 30;
      IOSleep (step * 1000);
      t += step;
      const uint64_t now = mach_absolute_time ();
      const uint64_t cmds = gCmds - lastCmds, bytes = gCopyBytes - lastBytes, blocks = gReadBlocks - lastBlocks;
      uint64_t cmdNs = 0, copyNs = 0, heldNs = 0, wallNs = 0, upNs = 0;
      absolutetime_to_nanoseconds (gCmdTicks - lastTicks, &cmdNs);
      absolutetime_to_nanoseconds (gCopyTicks - lastCopy, &copyNs);
      absolutetime_to_nanoseconds (gReadHeldTicks - lastHeld, &heldNs);
      absolutetime_to_nanoseconds (now - lastAt, &wallNs);
      absolutetime_to_nanoseconds (now, &upNs);
      if (!wallNs) wallNs = 1;
      uint64_t csReadNs = 0, csHashNs = 0, csWallNs = 0;
      absolutetime_to_nanoseconds (cs_native4k_read_ticks, &csReadNs);
      absolutetime_to_nanoseconds (cs_native4k_hash_ticks, &csHashNs);
      absolutetime_to_nanoseconds (cs_native4k_wall_ticks, &csWallNs);
      IOLog ("s9ufsperf: up %llu ms: cs4k %llu MiB, read %llu ms, hash %llu ms, wall %llu ms (workers %d); queued %llu (Data %llu), "
             "waits %llu\n", upNs / 1000000, cs_native4k_bytes >> 20, csReadNs / 1000000, csHashNs / 1000000, csWallNs / 1000000,
             cs_native4k_workers, gQReads, gQDataReads, gQWaits);
      IOLog ("s9ufsperf: up %llu ms: %llu reads (1:%llu 2-8:%llu 9-32:%llu 33+:%llu), %llu commands, %llu KiB (%llu KiB/s), "
             "device %llu us/cmd (%llu ms, %llu polls/cmd), copy %llu us/MiB (%llu ms), held %llu %%, total %llu MiB\n",
             upNs / 1000000, gReads - lastReads, gReadSizes[0] - lastSizes[0], gReadSizes[1] - lastSizes[1],
             gReadSizes[2] - lastSizes[2], gReadSizes[3] - lastSizes[3], cmds, bytes >> 10,
             blocks * 4 * 1000000000ULL / wallNs, cmds ? cmdNs / 1000 / cmds : 0, cmdNs / 1000000, cmds ? (gCmdPolls - lastPolls) / cmds : 0,
             bytes ? copyNs / 1000 * 1048576 / bytes : 0, copyNs / 1000000, heldNs * 100 / wallNs, (gReadBlocks * 4) >> 10);
      lastCmds = gCmds; lastTicks = gCmdTicks; lastPolls = gCmdPolls; lastCopy = gCopyTicks; lastBytes = gCopyBytes;
      lastBlocks = gReadBlocks; lastHeld = gReadHeldTicks; lastReads = gReads; lastAt = now;
      for (int i = 0; i < 4; i++) lastSizes[i] = gReadSizes[i];
    }
  }
  int execLog = 0;
  if (!PE_parse_boot_argn ("exec-log", &execLog, sizeof (execLog)) || execLog < 2) return;
  int wdog = 0;
  PE_parse_boot_argn ("s9wdog", &wdog, sizeof (wdog));
  // Every second for 25 s, then every 10 s while s9wdog keeps the phone up (pmsg's ring holds 64 KiB)
  int rounds = wdog > 25 ? 25 + (wdog - 25) / 10 : 25;
  for (int round = 1; round <= rounds; round++) {
    IOSleep (round <= 25 ? 1000 : 10000);
    uint64_t busy = gReadBusySince, ms = 0;
    if (busy) {
      absolutetime_to_nanoseconds (mach_absolute_time () - busy, &ms);
      ms /= 1000000;
    }
    IOLog ("s9ufsblock: %d: %llu reads, %llu blocks, %u errors, %d waiting, last %llu+%llu, %s %llu ms\n", round, gReads,
           gReadBlocks, gReadErrors, int (gReadWaiters), gReadLastBlock, gReadLastCount, busy ? "BUSY for" : "idle", ms);
  }
}

// s9wdog=<seconds>: feed RtLogDxe's APSS watchdog (it bites 30 s after ExitBootServices, and its 20-bit counters
// can't be set longer) from XNU for that long, then stop, so a run still ends in a reset with nothing to press.
// m3-root6: dyld reads the whole shared cache from SystemOS at about 15 MiB/s and was cut off at 30 s.
constexpr uint64_t kWdtBase = 0x17980000, kWdtRst = 0x04, kWdtEn = 0x08;
// native_wdog_stop_after (s): stop feeding s seconds from now, sooner than s9wdog, once a test has seen what it looked for
// (HidInputProbe.cpp, offline-hid-done). 0 while nobody asked.
volatile uint64_t gWdogStopAt;


// The CPU clocks UEFI leaves, and s9cpufreq=<step> to change them. sdm845's clusters (domain 0: CPUs 0-3, domain 1:
// CPUs 4-7) are run by firmware (OSM, with voltage done in hardware), as Linux's qcom-cpufreq-hw drives them: 0x0
// enable, 0x110 the frequency table (32-byte rows: bits 31:30 source, 7:0 the multiple of 19.2 MHz; source 0 is
// GPLL0/2, 300 MHz; the table ends where a frequency repeats), 0x920 the step asked for. s9cpufreq=99 takes each
// cluster's top step. Logged as s9cpu: lines, with a busy loop's speed before and after.
uint64_t loopMhz (void)
{
  uint64_t f = 0, t0 = 0, t1 = 0;
  __asm__ volatile ("mrs %0, cntfrq_el0" : "=r" (f));
  // With interrupts on: masked, the ~25 ms loop trips xnu-12377's interrupts-held-disabled check (625 us on DEVELOPMENT;
  // m4-ios27-ufs2). An interrupt or a preemption inside the loop only makes this log line read a little slow.
  __asm__ volatile ("isb\n\tmrs %0, cntpct_el0" : "=r" (t0));
  uint64_t n = 20000000;
  __asm__ volatile ("1: subs %0, %0, #1\n\tb.ne 1b" : "+r" (n) :: "cc");
  __asm__ volatile ("isb\n\tmrs %0, cntpct_el0" : "=r" (t1));
  // one iteration a cycle: MHz = iterations / microseconds
  const uint64_t us = f ? (t1 - t0) * 1000000 / f : 0;
  return us ? 20000000 / us : 0;
}

void cpuFreq (void)
{
  static const uint64_t kDomain[2] = { 0x17d43000, 0x17d45800 };
  int want = -1;
  PE_parse_boot_argn ("s9cpufreq", &want, sizeof (want));
  IOLog ("s9cpu: busy loop on cpu %d: %llu MHz\n", cpu_number (), loopMhz ());
  for (int d = 0; d < 2; d++) {
    IOMemoryMap *keep = nullptr;
    const uintptr_t r = mapPhys (kDomain[d], 0x1400, &keep);
    if (!r) continue;
    auto rd32 = [r] (unsigned o) { return *reinterpret_cast<volatile uint32_t *> (r + o); };
    char row[200];
    unsigned used = 0, steps = 0;
    uint32_t prev = 0, mhz[40] = {};
    for (unsigned i = 0; i < 40; i++) {
      const uint32_t data = rd32 (0x110 + i * 32);
      const uint32_t f = (data >> 30) ? (data & 0xff) * 192 / 10 : 300;
      if (i && f == prev) break;
      mhz[steps++] = prev = f;
    }
    for (unsigned i = 0; i < steps && used < sizeof (row) - 8; i++)
      used += (unsigned) snprintf (row + used, sizeof (row) - used, " %u", mhz[i]);
    const uint32_t enabled = rd32 (0x0), state = rd32 (0x920);
    IOLog ("s9cpu: domain %d: enable %x, step %u (%u MHz) of %u:%s\n", d, enabled, state,
           state < steps ? mhz[state] : 0, steps, row);
    if (want >= 0 && (enabled & 1) && steps) {
      uint32_t step = uint32_t (want) >= steps ? steps - 1 : uint32_t (want);
      // s9cpumax=<MHz> (Sdm845Thermal.cpp): never a step above it, here either
      int maxMhz = 0;
      if (PE_parse_boot_argn ("s9cpumax", &maxMhz, sizeof (maxMhz)) && maxMhz > 0)
        while (step > 0 && mhz[step] > uint32_t (maxMhz)) step--;
      *reinterpret_cast<volatile uint32_t *> (r + 0x920) = step;
      __asm__ volatile ("dsb sy" ::: "memory");
      IODelay (1000);
      IOLog ("s9cpu: domain %d: asked for step %u (%u MHz), reads %u\n", d, step, mhz[step], rd32 (0x920));
    }
    keep->release ();
  }
  if (want >= 0) IOLog ("s9cpu: busy loop on cpu %d: %llu MHz\n", cpu_number (), loopMhz ());
}

void ufsLogFlush (const char *why);   // s9datalog, after gDataBlock below
bool ufsFrameCapture (void);         // s9frame, after ufsLogFlush below

// s9reset=1: end the run with PSCI's SYSTEM_RESET2 (warm) or SYSTEM_RESET instead of waiting for the bite. The PMIC
// takes the watchdog's bite as a hard reset with power off (Lineage: "Triggered from Hard Reset", PS_HOLD), and DRAM
// decays while it is off: m3-check2's header came back with a flipped bit, m3-pdata4's pmsg was gone. The conduit is
// /psci's method, as ArmCpu's. Returns only if both calls fail; the watchdog then still bites.
void psciReset (void)
{
  int enabled = 0;
  if (!PE_parse_boot_argn ("s9reset", &enabled, sizeof (enabled)) || !enabled) return;
  IORegistryEntry *psci = IORegistryEntry::fromPath ("/psci", gIODTPlane);
  OSData *method = psci ? OSDynamicCast (OSData, psci->getProperty ("method")) : nullptr;
  bool smc = method && method->getLength () == 4 && !memcmp (method->getBytesNoCopy (), "smc", 4);
  bool hvc = method && method->getLength () == 4 && !memcmp (method->getBytesNoCopy (), "hvc", 4);
  if (psci) psci->release ();
  if (!smc && !hvc) {
    IOLog ("s9reset: no /psci method; the watchdog ends the run\n");
    return;
  }
  auto call = [hvc] (uint64_t function, uint64_t a, uint64_t b) -> int64_t {
    register uint64_t x0 __asm__ ("x0") = function;
    register uint64_t x1 __asm__ ("x1") = a;
    register uint64_t x2 __asm__ ("x2") = b;
    register uint64_t x3 __asm__ ("x3") = 0;
    if (hvc)
      __asm__ volatile ("hvc #0" : "+r" (x0), "+r" (x1), "+r" (x2), "+r" (x3) : : "x4", "x5", "x6", "x7", "x8", "x9",
                        "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "memory");
    else
      __asm__ volatile ("smc #0" : "+r" (x0), "+r" (x1), "+r" (x2), "+r" (x3) : : "x4", "x5", "x6", "x7", "x8", "x9",
                        "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "memory");
    return static_cast<int64_t> (x0);
  };
  // PSCI_FEATURES (0x8400000A) of SYSTEM_RESET2 (0xC4000012): 0 or more when it is there
  const int64_t reset2 = call (0x8400000AULL, 0xC4000012ULL, 0);
  IOLog ("s9reset: resetting through PSCI (%s; SYSTEM_RESET2 %lld)\n", hvc ? "hvc" : "smc", reset2);
  ufsLogFlush (nullptr);   // with the line above in it
  if (reset2 >= 0) call (0xC4000012ULL, 0, 0);   // reset type 0: SYSTEM_WARM_RESET
  const int64_t rc = call (0x84000009ULL, 0, 0);
  IOLog ("s9reset: PSCI returned %lld; the watchdog ends the run\n", rc);
  ufsLogFlush (nullptr);
}

// The Mac ends a run early (dev-ssh.sh --end, timed-run.sh once its SHELL_SCRIPT is done): it writes "end <token>" to kEndFile
// over the debug shell, and wdogMain stops feeding as native_wdog_stop_after (0) would. The file stays on #32, so only one with
// this boot's token counts (gBootToken, below). Checked every 2 s from kEndAfter s on.
constexpr const char *kEndFile = "/private/var/s9dev/run/end";
constexpr uint64_t kEndAfter = 45;

// This boot's token (2026-12-03), sysctl debug.s9boot: dev-ssh.sh --end and --reboot write it into the request, and only a
// request with it counts. The mtime rules before (a file newer than the first look and than this boot's dropbear.pid) misfired
// in slow boots: the first look came before the run files could be seen, and the phone's calendar restarts from the same
// value every boot, so the previous run's request looked new and the run ended itself at ~54 s, the watchdog biting 30 s
// later. That was every "governor lockup" on 24B156 (gov1/4/6/7/9, box2-4, l3a, usb0, mark1, wdog2/4, fix1; fix2's box:
// "stopped (reboot)") and the ~155 s ends of the slow boots without IPI polling (dpu1, wdog1).
char gBootToken[24];

// The request file's first 63 bytes as a string, or false
bool readRunFile (const char *path, char *buf, size_t size, vfs_context_t context)
{
  vnode_t vp = nullptr;
  int resid = 0;
  bzero (buf, size);
  if (vnode_open (path, FREAD, 0, 0, &vp, context) || !vp) return false;
  const bool ok = !vn_rdwr (UIO_READ, vp, buf, int (size) - 1, 0, UIO_SYSSPACE, IO_NOAUTH, vfs_context_ucred (context), &resid,
                            vfs_context_proc (context));
  vnode_close (vp, FREAD, context);
  return ok;
}

// "WORD TOKEN": the word (up to the first space) into what, and whether TOKEN is this boot's
bool requestFor (const char *buf, char *what, size_t size)
{
  size_t n = 0;
  while (n + 1 < size && buf[n] > ' ' && buf[n] < 0x7f) {
    what[n] = buf[n];
    n++;
  }
  what[n] = 0;
  const char *t = buf + n;
  while (*t == ' ') t++;
  const size_t tl = strlen (gBootToken);
  return n && tl && !strncmp (t, gBootToken, tl) && (t[tl] == 0 || t[tl] == '\n' || t[tl] == ' ' || t[tl] == '\r');
}

bool endAsked (void)
{
  vfs_context_t context = vfs_context_create (nullptr);
  if (!context) return false;
  char buf[64], word[16];
  const bool asked = readRunFile (kEndFile, buf, sizeof (buf), context) && requestFor (buf, word, sizeof (word));
  vfs_context_rele (context);
  return asked;
}

// Reboot requests (2026-11-28, dev-ssh.sh --reboot WHAT): kRebootFile holds "WHAT <token>", counted only with this boot's
// token, as kEndFile. "lineage" ends the run as kEndFile does. "ios" clears once.sh's eight U-Boot markers (+0x7BF0 in each 32 KiB of
// ramoops' dmesg zone), so the per-run U-Boot script boots UEFI again instead of Lineage, and rEFInd's run default (S9Log)
// brings up UniXNU's run default: the same entry. "menu" and any other word (an entry id) do that and also leave S9Log a
// mailbox (S9Log.c, RebootRequest; +0x7B00, eight copies) for one boot of the menu (300 s) or of that entry. Then the
// watchdog bites as for an end. A reset that loses DRAM loses the markers too, which also boots UEFI: only "lineage" can
// then come back wrong (to UEFI), as once.sh notes for any run.
constexpr const char *kRebootFile = "/private/var/s9dev/run/reboot";
constexpr uint64_t kRbBase = 0xa1300000, kRbStride = 0x8000, kRbMarker = 0x7bf0, kRbBox = 0x7b00;
constexpr uint32_t kRbMagic = 0x42523953;   // "S9RB"

// The request's word (at most 47 bytes, up to the first space or newline) when it carries this boot's token, or false
bool rebootAsked (char *what, size_t size)
{
  vfs_context_t context = vfs_context_create (nullptr);
  if (!context) return false;
  char buf[64];
  const bool asked = readRunFile (kRebootFile, buf, sizeof (buf), context) && requestFor (buf, what, size < 48 ? size : 48);
  vfs_context_rele (context);
  return asked;
}

// The request in misc's block (gMiscReq): the same 64 bytes as each DRAM copy, the rest of the block zero; an all-zero block
// clears it. Off LUN 0's I/O path, so a try-lock for up to 5 s (as ufsLogFlush), then WRITE(10) and SYNCHRONIZE CACHE.
bool miscRequestWrite (const uint32_t *box)
{
  if (!gMiscReq || !gLun0Lock || !gHost.virt) return false;
  bool locked = IOLockTryLock (gLun0Lock);
  for (int i = 0; !locked && i < 50; i++) {
    IOSleep (100);
    locked = IOLockTryLock (gLun0Lock);
  }
  if (!locked) return false;
  uint8_t *b = gHost.virt + kData;
  bzero (b, 4096);
  if (box) memcpy (b, box, 64);
  const bool ok = write4k (uint32_t (gMiscReq), 1) && syncCache ();
  IOLockUnlock (gLun0Lock);
  return ok;
}

void rebootPrepare (const char *what)
{
  if (!strcmp (what, "lineage")) {
    // A request left from an earlier boot mustn't send the next start to UEFI
    const bool cleared = miscRequestWrite (nullptr);
    if (gMiscReq) IOLog ("s9wdog: reboot lineage: misc's request block %s\n", cleared ? "cleared" : "not cleared");
    return;
  }
  // "ios" is kind 3 (no id): S9Log ignores it, but once.sh's U-Boot script boots UEFI again while a mailbox has the magic,
  // even when the run's token on the card (run.seen) says the run is over
  const uint32_t kind = !strcmp (what, "menu") ? 1 : !strcmp (what, "ios") ? 3 : 2, len = kind == 2 ? uint32_t (strlen (what)) : 0;
  uint32_t sum = kind + len;
  for (uint32_t i = 0; i < len; i++) sum += uint8_t (what[i]);
  uint32_t box[16] = { kRbMagic, kind, len, sum ^ 0x5a5a5a5aU };
  for (uint32_t i = 0; i < len; i++) box[4 + i / 4] |= uint32_t (uint8_t (what[i])) << (8 * (i % 4));
  // misc first: it is the copy that survives the bite
  const bool misc = miscRequestWrite (box);
  IOMemoryMap *keep = nullptr;
  const uintptr_t zone = mapPhys (kRbBase, 8 * kRbStride, &keep);
  if (zone) {
    for (unsigned copy = 0; copy < 8; copy++) {
      volatile uint32_t *marker = reinterpret_cast<volatile uint32_t *> (zone + copy * kRbStride + kRbMarker);
      volatile uint32_t *slot = reinterpret_cast<volatile uint32_t *> (zone + copy * kRbStride + kRbBox);
      marker[0] = 0;
      for (unsigned w = 1; w < 16; w++) slot[w] = box[w];
      __asm__ volatile ("dsb sy" ::: "memory");
      slot[0] = box[0];
    }
    __asm__ volatile ("dsb sy" ::: "memory");
    keep->release ();
  }
  IOLog ("s9wdog: reboot %s: mailbox kind %u in misc (%s) and DRAM (%s), U-Boot's markers cleared; UEFI comes next\n", what, kind,
         misc ? "written" : gMiscReq ? "write failed" : "none", zone ? "written" : "unmapped");
}

// The console going silent (m4-ios27-root43/44/45): XNU's console output stopped for good ~30 s before each reset, the
// feeding thread then blocked in its next IOLog, and the PMIC's watchdog reset the phone. So the feeding thread prints only while
// the console still moves (s9_lin_get's total grew in the last 10 s), never into a silent one, and keeps feeding; the UFS log's
// headers (their uptime) show how long it lived. If the console comes back, the silence is logged then.
volatile bool gConsoleQuiet;
// MobileGestalt's cache reset (2026-12-14, bt12; the user approved removing this one file): /private/var/s9dev/run/mgreset holding
// "mgreset <token>" (this boot's token, as kEndFile) makes the kernel remove MobileGestalt's cache once, through the file system's own
// VNOP_REMOVE. A root shell gets EPERM in that group container (no sandbox denial is logged: the directory itself is protected).
// MobileGestalt rebuilds the file at the next boot, which picks up /chosen properties that came after the Data volume's first boot
// (mac-address-bluetooth0: Settings' Bluetooth row; the [adt.product] values: the Settings glyph icons).
constexpr const char *kMgResetFile = "/private/var/s9dev/run/mgreset";
constexpr const char *kMgCacheDir = "/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.mobilegestaltcache/Library/Caches";
constexpr const char *kMgCacheName = "com.apple.MobileGestalt.plist";
constexpr const char *kIconCacheDir = "/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.lsd.iconscache/Library/Caches";
constexpr const char *kIconCacheName = "com.apple.IconsCache";
bool gMgResetDone;

// dir/name becomes dir/name.s9old, or .s9old2 to .s9old9: the first free one (VNOP_RENAME gets no target vnode, so it must not exist)
int setAside (const char *dir, const char *name, char *old, size_t size, vfs_context_t context)
{
  vnode_t dvp = nullptr, vp = nullptr;
  char path[320];
  snprintf (path, sizeof (path), "%s/%s", dir, name);
  int error = vnode_lookup (dir, 0, &dvp, context);
  if (!error) error = vnode_lookup (path, 0, &vp, context);
  if (!error) {
    error = EEXIST;
    for (unsigned n = 1; n < 10 && error == EEXIST; n++) {
      if (n == 1) snprintf (old, size, "%s.s9old", name);
      else snprintf (old, size, "%s.s9old%u", name, n);
      snprintf (path, sizeof (path), "%s/%s", dir, old);
      vnode_t there = nullptr;
      const int found = vnode_lookup (path, 0, &there, context);
      if (there) vnode_put (there);
      if (found == ENOENT) error = 0;
      else if (found) error = found;
    }
  }
  if (!error) {
    struct componentname from = {}, to = {};
    from.cn_nameiop = DELETE;
    from.cn_flags = ISLASTCN;
    from.cn_nameptr = const_cast<char *> (name);
    from.cn_namelen = int (strlen (name));
    to.cn_nameiop = RENAME;
    to.cn_flags = ISLASTCN;
    to.cn_nameptr = old;
    to.cn_namelen = int (strlen (old));
    error = VNOP_RENAME (dvp, vp, &from, dvp, nullptr, &to, context);
    if (!error) {cache_purge (vp); cache_purge (dvp);}
  }
  if (vp) vnode_put (vp);
  if (dvp) vnode_put (dvp);
  return error;
}

// The index-th name in dir that starts with prefix and ends in suffix; false when there is none
bool dirEntry (const char *dir, const char *prefix, const char *suffix, unsigned index, char *name, size_t size, vfs_context_t context)
{
  constexpr size_t kBytes = 4096;
  vnode_t vp = nullptr;
  if (vnode_lookup (dir, 0, &vp, context)) return false;
  char *buffer = static_cast<char *> (IOMallocData (kBytes));
  off_t at = 0;
  bool found = false;
  for (int eof = 0; buffer && !eof && !found;) {
    uio_t uio = uio_create (1, at, UIO_SYSSPACE, UIO_READ);
    if (!uio) break;
    uio_addiov (uio, CAST_USER_ADDR_T (buffer), kBytes);
    int entries = 0;
    const int error = VNOP_READDIR (vp, uio, 0, &eof, &entries, context);
    const size_t used = kBytes - size_t (uio_resid (uio));
    at = uio_offset (uio);
    uio_free (uio);
    if (error || !used) break;
    for (size_t o = 0; o + 8 < used && !found;) {
      const struct dirent *e = reinterpret_cast<const struct dirent *> (buffer + o);
      if (!e->d_reclen) break;
      const size_t length = e->d_namlen, head = strlen (prefix), tail = strlen (suffix);
      if (length < size && length >= head + tail && !strncmp (e->d_name, prefix, head) &&
          !strncmp (e->d_name + length - tail, suffix, tail) && index-- == 0) {
        memcpy (name, e->d_name, length);
        name[length] = 0;
        found = true;
      }
      o += e->d_reclen;
    }
  }
  if (buffer) IOFreeData (buffer, kBytes);
  vnode_put (vp);
  return found;
}

void mgResetIfAsked (void)
{
  vfs_context_t context = vfs_context_create (nullptr);
  if (!context) return;
  char buf[64], word[16];
  const bool asked = readRunFile (kMgResetFile, buf, sizeof (buf), context) && requestFor (buf, word, sizeof (word));
  if (asked && !strcmp (word, "iconreset")) {
    // iconreset (2026-12-14, approved): LaunchServices' icon store, built under the old device identity, keeps Settings' glyph icons
    // blank after the MobileGestalt reset (mg2). Its folder is renamed, not deleted, so it is kept and can be put back:
    // Library/Caches/com.apple.IconsCache -> com.apple.IconsCache.s9old; iOS builds a fresh one at the next boot.
    gMgResetDone = true;
    char old[72];
    const int error = setAside (kIconCacheDir, kIconCacheName, old, sizeof (old), context);
    IOLog ("s9mgreset: LaunchServices' icon cache %s%s (%d); it's rebuilt at the next boot\n", error ? "NOT moved aside" : "moved aside to ",
           error ? "" : old, error);
  } else if (asked && !strcmp (word, "lsreset")) {
    // lsreset (2026-12-22, approved): LaunchServices' database, built while /System/Cryptexes/OS led nowhere (Sdm845GpuProbe.cpp, cryptexView),
    // lacks WebKit's extensions, and lsd doesn't look at system content again on the same iOS build. Its folder is a data vault, so this is
    // done here: InternalDaemon/<some UUID>/Library/Caches/com.apple.LaunchServices-<version>.csstore gets the ending .s9old. lsd holds
    // the old one in memory: kill it (-9) once this is logged.
    gMgResetDone = true;
    static const char base[] = "/private/var/mobile/Containers/Data/InternalDaemon";
    unsigned moved = 0, seen = 0;
    int error = ENOENT;
    char uuid[72], name[72];
    for (unsigned n = 0; n < 200 && dirEntry (base, "", "", n, uuid, sizeof (uuid), context); n++) {
      if (uuid[0] == '.') continue;
      seen++;
      char dir[192];
      snprintf (dir, sizeof (dir), "%s/%s/Library/Caches", base, uuid);
      while (moved < 8 && dirEntry (dir, "com.apple.LaunchServices-", ".csstore", 0, name, sizeof (name), context)) {
        char old[72];
        error = setAside (dir, name, old, sizeof (old), context);
        if (error) break;
        moved++;
        IOLog ("s9mgreset: LaunchServices' database moved aside to %s\n", old);
      }
    }
    IOLog ("s9mgreset: lsreset: %u moved, last error %d, %u containers\n", moved, moved ? 0 : error, seen);
  } else if (asked && !strcmp (word, "mgreset")) {
    gMgResetDone = true;
    char path[256];
    snprintf (path, sizeof (path), "%s/%s", kMgCacheDir, kMgCacheName);
    vnode_t dvp = nullptr, vp = nullptr;
    int error = vnode_lookup (kMgCacheDir, 0, &dvp, context);
    if (!error) error = vnode_lookup (path, 0, &vp, context);
    if (!error) {
      struct componentname cn = {};
      cn.cn_nameiop = DELETE;
      cn.cn_flags = ISLASTCN;
      cn.cn_nameptr = const_cast<char *> (kMgCacheName);
      cn.cn_namelen = int (strlen (kMgCacheName));
      error = VNOP_REMOVE (dvp, vp, &cn, 0, context);
    }
    if (vp) vnode_put (vp);
    if (dvp) vnode_put (dvp);
    IOLog ("s9mgreset: MobileGestalt's cache %s (%d); it's rebuilt at the next boot\n", error ? "NOT removed" : "removed", error);
  }
  vfs_context_rele (context);
}

volatile uint64_t gConsoleQuietFrom;   // ns of uptime, while quiet

// The file checks, off the feeder (2026-12-03). endAsked and rebootAsked look files up on #32, and under the boot's heaviest
// reads (50-80 threads waiting on LUN 0's lock) a lookup can wait for a long time. While wdogMain made them itself, a long wait
// stopped the feeding and the watchdog reset the phone 30 s later, with nothing wrong in the box: box4, l3a, usb0 and mark1
// (xnu-ios27-gov-lowlittle, little free) all ended at the same tick, 84.1 s on the thermal clock, with no OSM write in flight.
// Now this thread makes the checks every 2 s and wdogMain only reads the flags, so feeding never waits on the disk.
// gWdogFedAt and gWdogCheckAt (mach_absolute_time of the last feed, and of the last finished check) go into the box.
volatile uint64_t gWdogStart, gWdogFedAt, gWdogCheckAt;
// wdog2 (2026-12-03): with the checks moved here the feeder still stopped (last fed ~56 s, the checks 0.2 s ago), so it waits
// somewhere else: gWdogPhase says where (1 loop top, 2 fed, 3 UFS log copy, 4 IOLog, 5 IOSleep, 6 end request seen, 7 reboot
// request seen, 8-10 stopped: by a test's stop time, after an end request, after a reboot request). While feeding is wanted
// (gWdogActive) and the feeder has been quiet over 6 s, the thermal thread feeds instead (native_wdog_rescue, counted).
volatile uint32_t gWdogPhase, gWdogRescues;
volatile bool gWdogActive;
volatile uintptr_t gWdt;
volatile uint64_t gWdogSeconds;   // s9wdog's limit, for the rescue
bool gEndAsked, gRebootAsked;
char gRebootWhat[48];

void wdogCheckMain (void *, wait_result_t)
{
  for (;;) {
    IOSleep (2000);
    uint64_t ns = 0;
    const uint64_t start = gWdogStart;
    if (start) absolutetime_to_nanoseconds (mach_absolute_time () - start, &ns);
    if (start && ns / 1000000000ULL >= kEndAfter) {
      if (!__atomic_load_n (&gEndAsked, __ATOMIC_ACQUIRE) && endAsked ()) __atomic_store_n (&gEndAsked, true, __ATOMIC_RELEASE);
      char what[48];
      if (!__atomic_load_n (&gRebootAsked, __ATOMIC_ACQUIRE) && rebootAsked (what, sizeof (what))) {
        strlcpy (gRebootWhat, what, sizeof (gRebootWhat));
        __atomic_store_n (&gRebootAsked, true, __ATOMIC_RELEASE);
      }
      if (!gMgResetDone) mgResetIfAsked ();
    }
    gWdogCheckAt = mach_absolute_time ();
  }
}

void wdogMain (void *, wait_result_t)
{
  int seconds = 0;
  if (!PE_parse_boot_argn ("s9wdog", &seconds, sizeof (seconds)) || seconds <= 0) return;
  IOMemoryMap *keep = nullptr;
  uintptr_t wdt = mapPhys (kWdtBase, 0x1000, &keep);
  if (!wdt) {
    IOLog ("s9wdog: can't map the watchdog\n");
    return;
  }
  uint64_t start = mach_absolute_time (), ns = 0;
  {
    uint64_t r = 0;
    read_random (&r, sizeof (r));
    snprintf (gBootToken, sizeof (gBootToken), "%016llx", (unsigned long long) (r ^ start));
  }
  gWdogStart = start;
  gWdt = wdt;
  gWdogSeconds = uint64_t (seconds);
  gWdogActive = true;
  {
    thread_t checker;
    if (kernel_thread_start (wdogCheckMain, nullptr, &checker) == KERN_SUCCESS) thread_deallocate (checker);
  }
  IOLog ("s9wdog: feeding for %d s (enabled %u)\n", seconds, *reinterpret_cast<volatile uint32_t *> (wdt + kWdtEn));
  for (int fed = 0;; fed++) {
    gWdogPhase = 1;
    absolutetime_to_nanoseconds (mach_absolute_time () - start, &ns);
    if (ns / 1000000000ULL >= uint64_t (seconds)) {
      gWdogActive = false;
      break;
    }
    static bool endSeen, rebootSeen;
    static uint32_t stopWhy;
    if (!endSeen && __atomic_load_n (&gEndAsked, __ATOMIC_ACQUIRE)) {
      endSeen = true;
      gWdogPhase = 6;
      stopWhy = 6;
      IOLog ("s9wdog: the Mac asked to end the run (%s) at %llu s\n", kEndFile, ns / 1000000000ULL);
      if (!gWdogStopAt || gWdogStopAt > mach_absolute_time ()) gWdogStopAt = mach_absolute_time ();
    }
    if (!rebootSeen && __atomic_load_n (&gRebootAsked, __ATOMIC_ACQUIRE)) {
      rebootSeen = true;
      gWdogPhase = 7;
      stopWhy = 7;
      IOLog ("s9wdog: the Mac asked to reboot into %s (%s) at %llu s\n", gRebootWhat, kRebootFile, ns / 1000000000ULL);
      rebootPrepare (gRebootWhat);
      if (!gWdogStopAt || gWdogStopAt > mach_absolute_time ()) gWdogStopAt = mach_absolute_time ();
    }
    if (gWdogStopAt && mach_absolute_time () >= gWdogStopAt) {
      absolutetime_to_nanoseconds (mach_absolute_time () - start, &ns);
      gWdogActive = false;
      gWdogPhase = stopWhy ? stopWhy + 3 : 8;   // 9: after an end request, 10: after a reboot request, 8: a test's stop time
      IOLog ("s9wdog: stopped feeding at %llu s, as the test asked; it bites within 30 s\n", ns / 1000000000ULL);
      keep->release ();
      ufsLogFlush ("the test asked");
      psciReset ();
      return;
    }
    *reinterpret_cast<volatile uint32_t *> (wdt + kWdtRst) = 1;
    gWdogFedAt = mach_absolute_time ();
    gWdogPhase = 2;
    // s9frame=<s>: from then on, the first composited frame on the panel goes to UFS (ufsFrameCapture; ufs-log.sh frame)
    static int frameAt = -1;
    if (frameAt < 0 && !PE_parse_boot_argn ("s9frame", &frameAt, sizeof (frameAt))) frameAt = 0;
    if (frameAt > 0 && ns / 1000000000ULL >= uint64_t (frameAt) && ufsFrameCapture ()) frameAt = 0;
    {
      static uint32_t lastTotal;
      static uint64_t movedAt;
      const char *lin = nullptr;
      uint32_t total = 0, cap = 0;
      s9_lin_get (&lin, &total, &cap);
      if (total != lastTotal || !movedAt) {
        if (gConsoleQuiet) {
          gConsoleQuiet = false;
          IOLog ("s9wdog: the console was silent from %llu s to %llu s\n", gConsoleQuietFrom / 1000000000ULL, ns / 1000000000ULL);
        }
        lastTotal = total;
        movedAt = ns;
      } else if (!gConsoleQuiet && ns - movedAt >= 10000000000ULL) {
        gConsoleQuietFrom = movedAt;
        gConsoleQuiet = true;
      }
    }
    gWdogPhase = 4;
    if (fed % 15 == 0 && !gConsoleQuiet) IOLog ("s9wdog: fed at %llu s (rescued %u times)\n", ns / 1000000000ULL, gWdogRescues);
    gWdogPhase = 3;
    ufsLogFlush (nullptr);
    gWdogPhase = 5;
    IOSleep (2000);   // also the UFS log copy's interval
  }
  if (!gConsoleQuiet) IOLog ("s9wdog: stopped feeding after %d s; it bites within 30 s\n", seconds);
  keep->release ();
  ufsLogFlush ("s9wdog ran out");
  psciReset ();
}

}  // namespace

extern "C" void native_wdog_stop_after (unsigned seconds)
{
  uint64_t delta = 0;
  nanoseconds_to_absolutetime (uint64_t (seconds) * 1000000000ULL, &delta);
  const uint64_t at = mach_absolute_time () + delta;
  if (!gWdogStopAt || at < gWdogStopAt) gWdogStopAt = at;
}

// Owner root acceptance for this board, what UniXNU's owner-root patches ask the board's storage
// (offline-owner-root-binding-audit, offline-owner-systemos-mount, offline-owner-cache-carrier):
// native_verified_block_root_authorized (dev) and native_verified_block_volume_device (uuid, ...).
//
// This is weaker than UniXNU's VerifiedRoot, and says so: nothing here hashes the blocks XNU reads.
// A volume is accepted only if all of these hold:
//   - s9rootauth=1 is on the command line;
//   - its IOMedia's UUID is the OS image's System volume or the SystemOS cryptex volume
//     (unixnu-s9plus/out/root-image/unixnu-root.json);
//   - it sits on GPT partition 30 (`unixnu`) or 31 (`unixnu-sysos`) respectively, of
//   - Sdm845UfsBlock, which is read only: it refuses writes and reports itself write protected.
// The images were written once from the IPSW and read back from flash against their SHA-256s
// (unixnu-s9plus/README.md, "The unixnu partitions"); the trust caches in the payload are Apple's
// own, pinned by the OS profile, so AMFI still checks every executable's code directory against them.
namespace {

// image: the SHA-256 of the partition image as written and read back from flash (out/root-image/unixnu-root.json)
struct OwnerVolume { const char *uuid; uint32_t partition; const char *role; const char *image; };
#if defined(S9_OWNER_VOLUMES_24B156)
// iOS 27.2.1 (24B156), written 2026-11-23 (build-sdm845-ufs-probe.py --fileset defines this): the volume UUIDs from the
// images' APFS volume superblocks (iOS27-IPSW/24B156/os/os.dmg, systemos/systemos.dmg), the SHA-256s of the images as
// written and read back from #30 and #31 (#30 hashed again on 2026-11-25 after m4-ios27-root1's one stray block was put back)
constexpr OwnerVolume kOwnerVolumes[] = {
  { "A37859E3-8716-4B68-826E-B8ED032F17BE", 30, "OS", "fc1e99eb48c1c4f733c1c0f5adee3f2ae42e54bf83bf8e55fb357495c94fa1ad" },
  { "53C0A0D3-5B60-4BDE-B1D7-F70E3526B9FF", 31, "SystemOS", "5dd6840557b06371956e2f3d94a527db853ac02c4714a17564e7a4cf98b9473e" },
};
#else
constexpr OwnerVolume kOwnerVolumes[] = {
  { "04769D26-2CA0-4825-B443-E2E5F88300F2", 30, "OS", "d8808bea18b949142b3e47bbcb780c3f22faaacd9b40a88f77c23557181edc9c" },
  { "8846FE78-2910-4297-AF97-D59BB6F8FC16", 31, "SystemOS", "b4908cde41d23e6bc05e6af51a2c9eeb00cf0f863a6a18b1600c96a3fd70414f" },
};
#endif

bool ownerRootEnabled (void)
{
  int enabled = 0;
  return PE_parse_boot_argn ("s9rootauth", &enabled, sizeof (enabled)) && enabled;
}

// The IOMedia whose BSD node is dev, retained, or null
IOService *mediaForDevice (dev_t device)
{
  OSDictionary *matching = IOService::serviceMatching ("IOMedia");
  OSIterator *iterator = matching ? IOService::getMatchingServices (matching) : nullptr;
  if (matching) matching->release ();
  IOService *found = nullptr;
  while (OSObject *object = iterator ? iterator->getNextObject () : nullptr) {
    IOService *media = OSDynamicCast (IOService, object);
    OSNumber *mjr = media ? OSDynamicCast (OSNumber, media->getProperty ("BSD Major")) : nullptr;
    OSNumber *mnr = media ? OSDynamicCast (OSNumber, media->getProperty ("BSD Minor")) : nullptr;
    if (!mjr || !mnr || makedev (mjr->unsigned32BitValue (), mnr->unsigned32BitValue ()) != device) continue;
    found = media;
    found->retain ();
    break;
  }
  if (iterator) iterator->release ();
  return found;
}

// Is this media one of kOwnerVolumes, on its partition, on Sdm845UfsBlock? Logs the decision.
int ownerMediaAuthorized (IOService *media, const char *why)
{
  OSString *uuid = OSDynamicCast (OSString, media->getProperty ("UUID"));
  OSString *bsd = OSDynamicCast (OSString, media->getProperty ("BSD Name"));
  const OwnerVolume *volume = nullptr;
  for (const OwnerVolume &v : kOwnerVolumes)
    if (uuid && !strcmp (uuid->getCStringNoCopy (), v.uuid)) volume = &v;
  uint32_t partition = 0;
  bool onBlock = false;
  int depth = 0;
  for (IOService *p = media->getProvider (); p && depth < 64; p = p->getProvider (), ++depth) {
    if (Sdm845UfsBlock *block = OSDynamicCast (Sdm845UfsBlock, p)) { onBlock = !block->isData (); break; }
    OSNumber *id = OSDynamicCast (OSNumber, p->getProperty ("Partition ID"));
    if (id && !partition) partition = id->unsigned32BitValue ();
  }
  // The acceptance rests on LUN 0 being read only: none with s9rootwrite, which makes #30 writable
  // s9rootwrite=2 keeps it (see gRootKeepAuth)
  int ok = volume && onBlock && partition == volume->partition && (!gRootEnd || gRootKeepAuth);
  if (volume && gRootEnd && !gRootKeepAuth) IOLog ("s9rootauth: %s refused: s9rootwrite made the root partition writable\n", why);
  if (volume && gRootEnd && gRootKeepAuth && ok && partition == 30)
    IOLog ("s9rootauth: %s: accepted with #30 writable (s9rootwrite=2)\n", why);
  IOLog ("s9rootauth: %s %s uuid %s: %s, partition %u, %s: %s\n", why, bsd ? bsd->getCStringNoCopy () : "(no BSD name)",
         uuid ? uuid->getCStringNoCopy () : "(none)", volume ? volume->role : "not an owner volume", partition,
         onBlock ? "on Sdm845UfsBlock" : "not on Sdm845UfsBlock", ok ? "accepted" : "refused");
  return ok;
}

}  // namespace

extern "C" int native_verified_block_root_authorized (dev_t device)
{
  if (!ownerRootEnabled ()) {
    IOLog ("s9rootauth: device %d,%d refused: s9rootauth=1 not given\n", int (major (device)), int (minor (device)));
    return 0;
  }
  IOService *media = mediaForDevice (device);
  if (!media) {
    IOLog ("s9rootauth: device %d,%d refused: no IOMedia\n", int (major (device)), int (minor (device)));
    return 0;
  }
  int ok = ownerMediaAuthorized (media, "root");
  media->release ();
  return ok;
}

// The per-volume digest UniXNU's owner boot manifest (offline-owner-boot-manifest.patch) combines into /chosen's
// boot-manifest-hash, which mount-phase-1 asks for (m3-root8). UniXNU's VerifiedRoot answers with its signed policy's
// digest; this board has no policy, so the digest is an identity, not a verification: SHA-384 over a fixed domain,
// the volume's UUID and the SHA-256 of the image written to its partition. Only for an accepted volume.
extern "C" int native_verified_block_manifest_sha384 (dev_t device, const char *uuid, uint8_t digest[48])
{
  if (!digest) return 0;
  bzero (digest, 48);
  if (!uuid || strlen (uuid) != 36 || !native_verified_block_root_authorized (device)) return 0;
  IOService *media = mediaForDevice (device);
  OSString *identity = media ? OSDynamicCast (OSString, media->getProperty ("UUID")) : nullptr;
  const OwnerVolume *volume = nullptr;
  for (const OwnerVolume &v : kOwnerVolumes)
    if (identity && !strcmp (identity->getCStringNoCopy (), uuid) && !strcmp (v.uuid, uuid)) volume = &v;
  if (media) media->release ();
  if (!volume) {
    IOLog ("s9rootauth: manifest digest for %s refused: not this device's owner volume\n", uuid);
    return 0;
  }
  static const char domain[] = "S9Plus.OwnerVolume.v1";
  SHA384_CTX context;
  SHA384_Init (&context);
  SHA384_Update (&context, domain, sizeof (domain));
  SHA384_Update (&context, volume->uuid, strlen (volume->uuid));
  SHA384_Update (&context, volume->image, strlen (volume->image));
  SHA384_Final (digest, &context);
  IOLog ("s9rootauth: manifest digest for %s (%s): %02x%02x%02x%02x...\n", volume->role, uuid, digest[0], digest[1],
         digest[2], digest[3]);
  return 1;
}

// UniXNU's GPU addon (zzy-native-gpu-addon-mount.patch, on with the owner Data mount and gpu-addon=1): the file the payload carries
// (unixnu build payload --gpu-addon, scripts/make-gpu-addon.py), which DarwinBoot places after the trust caches and names in
// /chosen/memory-map/GpuAddon. The kernel writes its files into the Data volume and mounts them over /System/Library/Extensions.
// RamBlock's native_ram_block_gpu_addon, which this board doesn't have. Boot memory: never freed. Returns 0 without one.
extern unsigned long gPhysBase, gPhysSize;
extern "C" int native_ram_block_gpu_addon (const uint8_t **addon, uint64_t *bytes)
{
  if (!addon || !bytes) return 0;
  *addon = nullptr;
  *bytes = 0;
  IORegistryEntry *map = IORegistryEntry::fromPath ("/chosen/memory-map", gIODTPlane);
  if (!map) return 0;
  OSData *range = OSDynamicCast (OSData, map->getProperty ("GpuAddon"));
  uint64_t physical = 0, size = 0;
  if (range && range->getLength () == 16) {
    memcpy (&physical, range->getBytesNoCopy (), 8);
    memcpy (&size, static_cast<const uint8_t *> (range->getBytesNoCopy ()) + 8, 8);
  }
  map->release ();
  if (!size || size > (UINT64_C (64) << 20) || (physical & 4095) || physical < gPhysBase || size > gPhysSize ||
      physical - gPhysBase > gPhysSize - size) {
    IOLog ("s9gpu: addon: none (%#llx, %#llx bytes)\n", (unsigned long long) physical, (unsigned long long) size);
    return 0;
  }
  *addon = reinterpret_cast<const uint8_t *> (ml_static_ptovirt (physical));
  if (!*addon) return 0;
  *bytes = size;
  IOLog ("s9gpu: addon: %#llx bytes at %#llx\n", (unsigned long long) size, (unsigned long long) physical);
  return 1;
}

extern "C" int native_verified_block_volume_device (const char *uuid, dev_t *device, char *path, size_t size)
{
  if (!uuid || !device || !path || size < 6 || strlen (uuid) != 36) return 0;
  *device = NODEV;
  path[0] = 0;
  if (!ownerRootEnabled ()) return 0;
  // m3-root2: launchd's exec asked for SystemOS before APFS had published its volume (UFS #31's
  // container is probed after the root's), and the caller doesn't retry. So wait here, up to 15 s,
  // for one IOMedia with this UUID and a BSD node; RtLogDxe's watchdog allows 30 s after
  // ExitBootServices, and launchd starts about 10 s in.
  unsigned matches = 0;
  bool named = false;
  dev_t candidate = NODEV;
  char candidatePath[64] = {};
  uint64_t start = mach_absolute_time (), ns = 0;
  for (int round = 0;; ++round) {
    matches = 0;
    named = false;
    candidate = NODEV;
    OSDictionary *matching = IOService::serviceMatching ("IOMedia");
    OSIterator *iterator = matching ? IOService::getMatchingServices (matching) : nullptr;
    if (matching) matching->release ();
    while (OSObject *object = iterator ? iterator->getNextObject () : nullptr) {
      IOService *media = OSDynamicCast (IOService, object);
      OSString *identity = media ? OSDynamicCast (OSString, media->getProperty ("UUID")) : nullptr;
      if (!identity || strcmp (identity->getCStringNoCopy (), uuid)) continue;
      ++matches;
      OSString *name = OSDynamicCast (OSString, media->getProperty ("BSD Name"));
      OSNumber *mjr = OSDynamicCast (OSNumber, media->getProperty ("BSD Major"));
      OSNumber *mnr = OSDynamicCast (OSNumber, media->getProperty ("BSD Minor"));
      if (!name || !mjr || !mnr || !name->getLength ()) continue;
      named = true;
      if (name->getLength () >= sizeof (candidatePath) - 6 || name->getLength () >= size - 6 ||
          !ownerMediaAuthorized (media, "volume")) continue;
      candidate = makedev (mjr->unsigned32BitValue (), mnr->unsigned32BitValue ());
      snprintf (candidatePath, sizeof (candidatePath), "/dev/%s", name->getCStringNoCopy ());
    }
    if (iterator) iterator->release ();
    absolutetime_to_nanoseconds (mach_absolute_time () - start, &ns);
    if ((matches && named) || ns > 15000000000ULL) break;
    if (round % 10 == 0) IOLog ("s9rootauth: volume %s: waiting, %u media so far, %llu ms\n", uuid, matches, ns / 1000000);
    IOSleep (100);
  }
  if (matches != 1 || candidate == NODEV) {
    IOLog ("s9rootauth: volume %s: %u media after %llu ms, %s\n", uuid, matches, ns / 1000000,
           candidate == NODEV ? "none accepted" : "not unique");
    // What is there: every IOMedia with its BSD node, UUID and content hint
    OSDictionary *matching = IOService::serviceMatching ("IOMedia");
    OSIterator *iterator = matching ? IOService::getMatchingServices (matching) : nullptr;
    if (matching) matching->release ();
    while (OSObject *object = iterator ? iterator->getNextObject () : nullptr) {
      IOService *media = OSDynamicCast (IOService, object);
      if (!media) continue;
      OSString *name = OSDynamicCast (OSString, media->getProperty ("BSD Name"));
      OSString *id = OSDynamicCast (OSString, media->getProperty ("UUID"));
      OSString *content = OSDynamicCast (OSString, media->getProperty ("Content"));
      if (name && !strncmp (name->getCStringNoCopy (), "disk0s", 6) && strcmp (name->getCStringNoCopy (), "disk0s30") &&
          strcmp (name->getCStringNoCopy (), "disk0s31")) continue;
      IOLog ("s9rootauth:   %s %s uuid %s content %s\n", name ? name->getCStringNoCopy () : "(no BSD name)", media->getName (),
             id ? id->getCStringNoCopy () : "(none)", content ? content->getCStringNoCopy () : "(none)");
    }
    if (iterator) iterator->release ();
    return 0;
  }
  IOLog ("s9rootauth: volume %s is %s after %llu ms\n", uuid, candidatePath, ns / 1000000);
  *device = candidate;
  strlcpy (path, candidatePath, size);
  return 1;
}

// The Data volume (CONFIG_XNU_OWNER_DATA_MOUNT with CONFIG_XNU_NATIVE_RAM_BLOCK). m3-data1: XNU's md0 over the payload's
// RAMDisk is a BSD-only device, so no IOMedia and no APFS container: mounting /dev/md0 failed "invalid fsindex". So the
// same memory is served as a second, writable Sdm845UfsBlock, IOStorageFamily publishes it, APFS publishes the
// container's Data volume (diskNs1), and native_ram_block_volume_seed hands that to the kernel's Data mount. Every
// boot starts again from the image (UniXNU-star2qlte/scripts/make-data-ramdisk.py). Only with s9rootauth=1; the rd=md0
// entries root on the same memory.
namespace {

Sdm845UfsBlock *gDataBlock;
uint64_t gDataPhys, gDataBytes, gDataSeedBytes;
uint8_t *gDataVirt;

// s9datalog=1 (with s9datapart=1): the last 16 MiB of unixnu-data hold XNU's log, outside the APFS container (the
// seed's container is that much smaller than the partition; the Data device ends before it). Every 5 s (wdogMain) and
// once more as the run ends, the pmsg area's 256 KiB (RtLogDxe's firmware log and s9-pmsg-console.patch's XNU log, in
// pmsg's layout) go to one of two slots in turn: 64 blocks of the area, then a header block. A reset that clears
// DRAM (the PMIC's hard reset, m3-pdata4) then loses at most the last 2 s. Lineage reads it with ufs-log.sh.
// After the two slots (block 130 of the area) comes the whole console, linear: s9-pmsg-console.patch keeps every byte in
// an 8 MiB buffer (s9_lin_get), and each flush appends what is new: the data blocks first, then a header block
// ("S9LINLOG", version, sequence, bytes kept, bytes offered, capacity, uptime ns; the magic again at its end). The last
// two blocks are written again each time, so a line that was still being copied in is complete on the next round.
constexpr uint64_t kLogBlocks = 4096, kLogSlot = 65, kPmsgPhys = 0xA13C0000, kLinHead = 2 * kLogSlot;
constexpr uint32_t kPmsgBytes = 0x40000;
uint64_t gLogFirst;   // the log area's first block on LUN 0, 0 when unused
uint32_t gLogSeq;
uint32_t gLinDone;    // bytes of the linear log already on UFS for good
uintptr_t gPmsg;
IOMemoryMap *gPmsgMap;

// The DMA area is not cacheable memory: plain 64-bit stores only (no memcpy, which may use DC ZVA)
void dmaCopy (const void *src, uint32_t bytes)
{
  const uint64_t *from = static_cast<const uint64_t *> (src);
  volatile uint64_t *to = reinterpret_cast<volatile uint64_t *> (gHost.virt + kData);
  for (uint32_t i = 0; i < bytes / 8; i++) to[i] = from[i];
}

// The linear log's new blocks, then its header. Called with the data block's lock held.
bool linFlush (uint32_t seq, uint64_t ns)
{
  const char *lin = nullptr;
  uint32_t total = 0, cap = 0;
  s9_lin_get (&lin, &total, &cap);
  if (!lin || !cap || kLinHead + 1 + cap / 4096 > kLogBlocks) return false;
  const uint32_t have = total < cap ? total : cap;
  const uint32_t end = (have + 4095) & ~4095u;
  const uint64_t first = gLogFirst + kLinHead + 1;
  for (uint32_t at = gLinDone & ~4095u; at < end; at += kDataMax) {
    const uint32_t n = end - at < kDataMax ? end - at : kDataMax;
    dmaCopy (lin + at, n);
    if (!write4k (uint32_t (first + at / 4096), n / 4096)) return false;
  }
  static uint8_t h[4096];   // not on the stack: this runs on the watchdog thread and from the GPU probe
  bzero (h, sizeof h);
  memcpy (h, "S9LINLOG", 8);
  const uint32_t words[5] = { 1, seq, have, total, cap };
  memcpy (h + 8, words, sizeof words);
  memcpy (h + 28, &ns, sizeof ns);
  memcpy (h + 4088, "S9LINLOG", 8);
  dmaCopy (h, 4096);
  if (!write4k (uint32_t (gLogFirst + kLinHead), 1)) return false;
  gLinDone = have > 8192 ? have - 8192 : 0;
  return true;
}

void ufsLogFlush (const char *why)
{
  IOLock *lock = gDataBlock ? gDataBlock->lock () : gLogLock;
  if (!gLogFirst || !lock) return;
  if (!gPmsg && !(gPmsg = mapPhys (kPmsgPhys, kPmsgBytes, &gPmsgMap))) return;
  if (why && !gConsoleQuiet) IOLog ("s9datalog: last copy to UFS (%s)\n", why);
  const uint32_t seq = ++gLogSeq;
  const uint64_t slot = gLogFirst + (seq & 1) * kLogSlot;
  uint64_t ns = 0;
  absolutetime_to_nanoseconds (mach_absolute_time (), &ns);
  // Not IOLockLock: this runs on the watchdog's feeding thread, and LUN 0's lock is every UFS request's. A request that hangs
  // would stop the feeding, and the PMIC's watchdog then resets the phone with nothing logged (m4-ios27-root43/44, from
  // s9datalog=1 on). A busy lock skips this copy (the next one carries its bytes); only the last copy waits, up to 5 s.
  bool locked = IOLockTryLock (lock);
  for (int i = 0; !locked && why && i < 50; i++) {
    IOSleep (100);
    locked = IOLockTryLock (lock);
  }
  if (!locked) {
    static uint32_t busy;
    --gLogSeq;
    if ((++busy <= 8 || busy % 32 == 0) && !gConsoleQuiet) IOLog ("s9datalog: UFS busy, copy skipped (%u so far)\n", busy);
    return;
  }
  bool ok = true;
  for (uint32_t done = 0; ok && done < kPmsgBytes; done += kDataMax) {
    // 64-bit loads: the area is mapped as device memory, where unaligned or pair loads fault
    const volatile uint64_t *from = reinterpret_cast<const volatile uint64_t *> (gPmsg + done);
    uint64_t *to = reinterpret_cast<uint64_t *> (gHost.virt + kData);
    for (uint32_t i = 0; i < kDataMax / 8; i++) to[i] = from[i];
    ok = write4k (uint32_t (slot + 1 + done / 4096), kDataMax / 4096);
  }
  if (ok) {
    // The header last, so a slot is whole when its header names it: magic, version, sequence, area bytes, uptime ns
    uint8_t *h = gHost.virt + kData;
    bzero (h, 4096);
    memcpy (h, "S9UFSLOG", 8);
    const uint32_t words[3] = { 1, seq, kPmsgBytes };
    memcpy (h + 8, words, sizeof words);
    memcpy (h + 20, &ns, sizeof ns);
    // Past the reader's fields (m4-ios27-root46): the display's accepted swaps and the console's byte count, so a copy made
    // while the console is silent still shows whether iOS draws (LegacyDisplayProbe.cpp's counter; 0 without the display)
    {
      const char *lin = nullptr;
      uint32_t total = 0, cap = 0;
      s9_lin_get (&lin, &total, &cap);
      const uint32_t extra[3] = { 0x53393436, &native_legacy_swap_accepted_count ? native_legacy_swap_accepted_count : 0, total };
      memcpy (h + 32, extra, sizeof extra);
    }
    memcpy (h + 4088, "S9UFSLOG", 8);
    ok = write4k (uint32_t (slot), 1) && syncCache ();
  }
  static uint32_t linFailures;
  const bool linOk = linFlush (seq, ns) && syncCache ();
  IOLockUnlock (lock);
  if (!linOk && (++linFailures <= 8 || linFailures % 32 == 0) && !gConsoleQuiet)
    IOLog ("s9datalog: linear log copy %u failed (%u failures so far)\n", seq, linFailures);
  // Every failure counts; the first eight and then one in 32 are logged (they reach UFS only once a later copy works)
  static uint32_t failures;
  if (!ok && (++failures <= 8 || failures % 32 == 0) && !gConsoleQuiet)
    IOLog ("s9datalog: copy %u to block %llu failed (%u failures so far)\n", seq, slot, failures);
  if (seq == 1)
    IOLog ("s9datalog: copying the log to blocks %llu-%llu every 2 s, the linear log from block %llu\n", gLogFirst,
           gLogFirst + 2 * kLogSlot - 1, gLogFirst + kLinHead);
}

// s9frame: the frame the display scans out, to block 3000 of the log area (after the linear log's 8 MiB): a header block
// ("S9FRAME1", version, columns, rows, the surface's stride and display address, uptime ns, then VIG0's and VIG1's fetch
// registers; the magic again at its end), then every other pixel of every other row, as the surface holds them (4 bytes each),
// read through the display's own page tables (native_ufs_dpu_translate). False until VIG0 fetches a composited surface (not
// the boot buffer, which it shows while the panel sleeps), so the caller tries again. ufs-log.sh frame turns it into a PNG.
constexpr uint64_t kFrameHead = 3000;
constexpr uint32_t kVigRegs[10] = { 0x00, 0x04, 0x08, 0x0c, 0x10, 0x14, 0x24, 0x30, 0x34, 0x38 };   // size, img size, src xy,
                                                                                                    // out size, out xy, addr,
                                                                                                    // ystride, format, unpack, op
bool ufsFrameCapture (void)
{
  IOLock *lock = gDataBlock ? gDataBlock->lock () : gLogLock;
  if (!gLogFirst || !lock) return true;   // nowhere to put it: don't try again
  static IOMemoryMap *vigKeep;
  static uintptr_t vig;
  if (!vig && !(vig = mapPhys (0xae05000, 0x3000, &vigKeep))) return true;
  uint32_t regs[2][10];
  for (unsigned p = 0; p < 2; p++)
    for (unsigned k = 0; k < 10; k++) regs[p][k] = *reinterpret_cast<volatile uint32_t *> (vig + p * 0x2000 + kVigRegs[k]);
  const uint32_t src = regs[0][5], stride = regs[0][6] & 0xffff;
  if (src >= 0x80000000U || !stride || !native_ufs_dpu_translate (src)) return false;
  uint32_t height = regs[0][1] >> 16;
  if (!height || height > 4096) height = 2960;
  const uint32_t cols = stride / 8, rows = height / 2, bytes = cols * rows * 4, blocks = (bytes + 4095) / 4096;
  if (kFrameHead + 1 + blocks > kLogBlocks) { IOLog ("s9frame: %u x %u does not fit\n", cols, rows); return true; }
  IOLockLock (lock);
  volatile uint64_t *to = reinterpret_cast<volatile uint64_t *> (gHost.virt + kData);
  uint32_t fill = 0, unmapped = 0, written = 0;
  uint64_t page = ~0ULL, pagePa = 0;
  bool ok = true;
  auto pixel = [&] (uint32_t x, uint32_t y) -> uint32_t {
    const uint32_t iova = src + 2 * y * stride + 2 * x * 4;
    if ((iova & ~0xfffU) != page) { page = iova & ~0xfffU; pagePa = native_ufs_dpu_translate (page); }
    if (!pagePa) { ++unmapped; return 0; }
    return ml_phys_read_word (static_cast<vm_offset_t> (pagePa | (iova & 0xfff)));
  };
  for (uint32_t y = 0; ok && y < rows; y++)
    for (uint32_t x = 0; ok && x < cols; x += 2) {
      to[fill / 8] = uint64_t (pixel (x, y)) | uint64_t (pixel (x + 1, y)) << 32;
      fill += 8;
      if (fill == kDataMax) { ok = write4k (uint32_t (gLogFirst + kFrameHead + 1 + written / 4096), kDataMax / 4096); written += fill; fill = 0; }
    }
  if (ok && fill) {
    while (fill & 4095) { to[fill / 8] = 0; fill += 8; }
    ok = write4k (uint32_t (gLogFirst + kFrameHead + 1 + written / 4096), fill / 4096);
  }
  uint64_t ns = 0;
  absolutetime_to_nanoseconds (mach_absolute_time (), &ns);
  if (ok) {
    uint8_t *h = gHost.virt + kData;
    bzero (h, 4096);
    memcpy (h, "S9FRAME1", 8);
    const uint32_t words[5] = { 1, cols, rows, stride, src };
    memcpy (h + 8, words, sizeof words);
    memcpy (h + 28, &ns, sizeof ns);
    memcpy (h + 36, regs, sizeof regs);
    memcpy (h + 4088, "S9FRAME1", 8);
    ok = write4k (uint32_t (gLogFirst + kFrameHead), 1) && syncCache ();
  }
  IOLockUnlock (lock);
  IOLog ("s9frame: %s at %llu s: %u x %u from %#x, stride %#x, %u unmapped\n", ok ? "captured" : "write failed",
         ns / 1000000000ULL, cols, rows, src, stride, unmapped);
  for (unsigned p = 0; p < 2; p++)
    IOLog ("s9frame: VIG%u size %#x img %#x src xy %#x out size %#x out xy %#x addr %#x ystride %#x format %#x unpack %#x op %#x\n",
           p, regs[p][0], regs[p][1], regs[p][2], regs[p][3], regs[p][4], regs[p][5], regs[p][6], regs[p][7], regs[p][8], regs[p][9]);
  return true;
}

}  // namespace

// For Sdm845GpuProbe.cpp: copy the log to UFS now, before a register read that may stall the bus
extern "C" void native_s9_ufs_log_flush (void)
{
  ufsLogFlush (nullptr);
}

namespace {

// s9datapart=1: the Data volume is kept on UFS, in LUN 0's GPT entry "unixnu-data" (typed APFS), written once with the
// seed image from Lineage. Every boot after the first is then a normal boot: lsd, dyld and the daemons keep their state.
// The device is a writable view of that partition only, behind LUN 0's lock (one host, one DMA buffer).
bool startDataPart (IOService *provider, Sdm845UfsBlock *lun0)
{
  unsigned enabled = 0;
  if (!PE_parse_boot_argn ("s9datapart", &enabled, sizeof (enabled)) || !enabled) return false;
  // Found by LUN 0's start, before it registered (so LUN 0 never served this range unzeroed)
  const uint64_t first = gPartFirst, end = gPartEnd;
  if (!end) return true;   // asked for, so no RAM fallback: a run then shows the missing Data mount
  Sdm845UfsBlock *block = new Sdm845UfsBlock;
  if (!block || !block->init (nullptr)) {
    if (block) block->release ();
    return true;
  }
  unsigned logged = 0;
  const uint64_t keep = PE_parse_boot_argn ("s9datalog", &logged, sizeof (logged)) && logged ? kLogBlocks : 0;
  gDataBytes = (end - first + 1 - keep) * 4096;
  if (!block->attach (provider) || !block->startPart (provider, lun0->lock (), first, end - first + 1 - keep)) {
    IOLog ("s9data: partition device start failed\n");
    block->detach (provider);
    block->release ();
    gDataBytes = 0;   // LUN 0 keeps serving zeros there
    return true;
  }
  gDataBlock = block;
  if (keep) gLogFirst = end + 1 - keep;
  IOLog ("s9data: unixnu-data, blocks %llu-%llu (%llu MiB for Data), writable, kept%s\n", first, end, gDataBytes >> 20,
         keep ? "; the last 16 MiB hold the log" : "");
  return true;
}

void startDataBlock (IOService *provider, Sdm845UfsBlock *lun0)
{
  if (!ownerRootEnabled ()) return;
  if (startDataPart (provider, lun0)) return;
  if (gLogOnlyEnd && !gLogFirst) {
    gLogLock = lun0->lock ();
    gLogFirst = gLogOnlyFirst;
    IOLog ("s9datalog: the log only, blocks %llu-%llu of unixnu-data (no Data partition)\n", gLogOnlyFirst, gLogOnlyEnd);
  }
  IORegistryEntry *map = IORegistryEntry::fromPath ("/chosen/memory-map", gIODTPlane);
  OSData *data = map ? OSDynamicCast (OSData, map->getProperty ("RAMDisk")) : nullptr;
  if (!data || data->getLength () < 2 * sizeof (uintptr_t)) {
    IOLog ("s9data: no RAMDisk in /chosen/memory-map\n");
    if (map) map->release ();
    return;
  }
  const uintptr_t *parms = static_cast<const uintptr_t *> (data->getBytesNoCopy ());
  uint64_t phys = parms[0], bytes = parms[1];
  map->release ();
  if (!bytes || (bytes & 4095) || (phys & 4095) || bytes > (1ULL << 30)) {
    IOLog ("s9data: RAMDisk %#llx size %#llx unusable\n", phys, bytes);
    return;
  }
  uint8_t *virt = reinterpret_cast<uint8_t *> (ml_static_ptovirt (phys));
  uint64_t seed = bytes;
  // s9datamib=<MiB>: a Data disk larger than the payload's ramdisk (DarwinBoot copies at most 256 MiB). m3-long1: the
  // 192 MiB volume filled within 20 minutes. The image is then an APFS container of that size with only its nonzero
  // beginning in the ramdisk (make-data-ramdisk.py --container-mib): the disk is zeroed, wired kernel memory with the
  // ramdisk copied to its start.
  unsigned mib = 0;
  if (virt && PE_parse_boot_argn ("s9datamib", &mib, sizeof (mib)) && mib) {
    uint64_t want = uint64_t (mib) << 20;
    if (want < bytes || mib > 2048) {
      IOLog ("s9data: s9datamib=%u refused (ramdisk %llu MiB, at most 2048)\n", mib, bytes >> 20);
      return;
    }
    uint8_t *disk = static_cast<uint8_t *> (IOMallocAligned (vm_size_t (want), 4096));
    if (!disk) {
      IOLog ("s9data: no %u MiB for the Data disk\n", mib);
      return;
    }
    bzero (disk, size_t (want));
    memcpy (disk, virt, size_t (bytes));
    virt = disk;
    bytes = want;
  }
  Sdm845UfsBlock *block = new Sdm845UfsBlock;
  if (!virt || !block || !block->init (nullptr)) {
    IOLog ("s9data: no block device\n");
    if (block) block->release ();
    return;
  }
  gDataPhys = phys;
  gDataBytes = bytes;
  gDataSeedBytes = seed;
  gDataVirt = virt;
  if (!block->attach (provider) || !block->startRam (provider, virt, bytes / 4096)) {
    IOLog ("s9data: start failed\n");
    block->detach (provider);
    block->release ();
    gDataBytes = 0;
    return;
  }
  gDataBlock = block;
  IOLog ("s9data: RAMDisk at %#llx, %llu MiB seed, %llu MiB disk, writable\n", phys, seed >> 20, bytes >> 20);
}

}  // namespace

bool Sdm845UfsBlock::startPart (IOService *provider, IOLock *lun0, uint64_t first, uint64_t count)
{
  if (!IOBlockStorageDevice::start (provider)) return false;
  gate = lun0;
  base = first;
  blocks = count;
  part = true;
  registerService ();
  return true;
}

IOReturn Sdm845UfsBlock::doSynchronize (UInt64, UInt64, IOStorageSynchronizeOptions)
{
  if (!part && (ram || !gRootEnd)) return kIOReturnSuccess;
  IOLockLock (gate);
  bool ok = syncCache ();
  IOLockUnlock (gate);
  return ok ? kIOReturnSuccess : kIOReturnIOError;
}

bool Sdm845UfsBlock::startRam (IOService *provider, uint8_t *memory, uint64_t count)
{
  if (!IOBlockStorageDevice::start (provider) || !(gate = IOLockAlloc ())) return false;
  ram = memory;
  blocks = count;
  registerService ();
  return true;
}

// The Data volume for the kernel's owner Data mount: its device and node, the seed's base and size, and the SHA-256 of
// the image as it is now (before the mount). Waits up to 15 s for APFS to publish the volume.
extern "C" int native_ram_block_volume_seed (const char *uuid, dev_t *device, char *path, size_t pathsize,
                                             uint64_t *base, uint64_t *size, uint8_t *sha256)
{
  if (!uuid || !device || !path || pathsize < 16 || !base || !size || !sha256 || strlen (uuid) != 36) return 0;
  // s9datauuid=<uuid>: the Data volume to look for instead of the kernel's CONFIG_XNU_OWNER_DATA_VOLUME_UUID, so the
  // UFS Data partition's own image (make-data-ramdisk.py --partition) and the RAM image can both be booted
  static char override[40];
  if (PE_parse_boot_argn ("s9datauuid", override, sizeof (override)) && strlen (override) == 36) uuid = override;
  *device = NODEV;
  path[0] = 0;
  if (!gDataBlock || !gDataBytes) {
    IOLog ("s9data: volume %s: no Data disk\n", uuid);
    return 0;
  }
  uint64_t start = mach_absolute_time (), ns = 0;
  dev_t found = NODEV;
  char node[64] = {};
  for (int round = 0;; ++round) {
    OSDictionary *matching = IOService::serviceMatching ("IOMedia");
    OSIterator *iterator = matching ? IOService::getMatchingServices (matching) : nullptr;
    if (matching) matching->release ();
    while (OSObject *object = iterator ? iterator->getNextObject () : nullptr) {
      IOService *media = OSDynamicCast (IOService, object);
      OSString *identity = media ? OSDynamicCast (OSString, media->getProperty ("UUID")) : nullptr;
      if (!identity || strcmp (identity->getCStringNoCopy (), uuid)) continue;
      OSString *name = OSDynamicCast (OSString, media->getProperty ("BSD Name"));
      OSNumber *mjr = OSDynamicCast (OSNumber, media->getProperty ("BSD Major"));
      OSNumber *mnr = OSDynamicCast (OSNumber, media->getProperty ("BSD Minor"));
      if (!name || !mjr || !mnr || !name->getLength () || name->getLength () >= sizeof (node) - 6) continue;
      bool onData = false;
      int depth = 0;
      for (IOService *p = media->getProvider (); p && depth < 64; p = p->getProvider (), ++depth)
        if (p == gDataBlock) { onData = true; break; }
      if (!onData) {
        IOLog ("s9data: %s has the Data UUID but isn't on the Data RAM disk, ignored\n", name->getCStringNoCopy ());
        continue;
      }
      found = makedev (mjr->unsigned32BitValue (), mnr->unsigned32BitValue ());
      snprintf (node, sizeof (node), "/dev/%s", name->getCStringNoCopy ());
    }
    if (iterator) iterator->release ();
    absolutetime_to_nanoseconds (mach_absolute_time () - start, &ns);
    if (found != NODEV || ns > 15000000000ULL) break;
    if (round % 10 == 0) IOLog ("s9data: volume %s: waiting, %llu ms\n", uuid, ns / 1000000);
    IOSleep (100);
  }
  if (found == NODEV) {
    IOLog ("s9data: volume %s: not published after %llu ms\n", uuid, ns / 1000000);
    return 0;
  }
  SHA256_CTX context;
  SHA256_Init (&context);
  if (gDataVirt) SHA256_Update (&context, gDataVirt, size_t (gDataSeedBytes));   // the seed as delivered, not the zeroed rest
  // (the UFS Data disk has no seed in memory: the hash is of nothing, and only recorded)
  SHA256_Final (sha256, &context);
  IOLog ("s9data: volume %s is %s after %llu ms, seed sha256 %02x%02x%02x%02x...\n", uuid, node, ns / 1000000,
         sha256[0], sha256[1], sha256[2], sha256[3]);
  *device = found;
  strlcpy (path, node, pathsize);
  *base = gDataPhys;
  *size = gDataBytes;
  return 1;
}

// The live console (2026-11-28): s9-pmsg-console.patch keeps every console byte in a ring that this attaches (s9con=<MiB>,
// default 8; 0 off), and sysctl debug.s9con reads it, so the debug shell's s9klog streams the kernel's log to the Mac while iOS
// runs. The call takes { from, upto } (console byte offsets) as its new value and returns { from, total, gap_lo, gap_hi } and
// then the bytes [from, min(upto, total)), at most 64 KiB; from moves past what the ring has dropped and the gap between the
// 64 KiB linear copy and the attach.
extern "C" {
void s9_live_attach (char *buf, uint32_t cap);
uint32_t s9_live_read (uint64_t *from, uint64_t upto, char *out, uint32_t len, uint64_t *total, uint64_t *gap_lo,
                       uint64_t *gap_hi);
}
SYSCTL_DECL (_debug);
static int s9conSysctl (struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  if (proc_suser (current_proc ())) return EPERM;   // root's debug shell alone
  struct { uint64_t from, upto; } in = { 0, 0 };
  struct { uint64_t from, total, gapLo, gapHi; } hdr = {};
  constexpr uint32_t kChunk = 65536;
  if (req->newptr != USER_ADDR_NULL) {
    if (req->newlen != sizeof (in)) return EINVAL;
    const int e = SYSCTL_IN (req, &in, sizeof (in));
    if (e) return e;
  }
  if (req->oldptr == USER_ADDR_NULL) {
    req->oldidx = sizeof (hdr) + kChunk;
    return 0;
  }
  const size_t room = req->oldlen > sizeof (hdr) ? req->oldlen - sizeof (hdr) : 0;
  char *tmp = static_cast<char *> (IOMallocData (kChunk));
  if (!tmp) return ENOMEM;
  hdr.from = in.from;
  const uint32_t n = s9_live_read (&hdr.from, in.upto, tmp, uint32_t (room < kChunk ? room : kChunk), &hdr.total, &hdr.gapLo,
                                   &hdr.gapHi);
  int e = SYSCTL_OUT (req, &hdr, sizeof (hdr));
  if (!e && n) e = SYSCTL_OUT (req, tmp, n);
  IOFreeData (tmp, kChunk);
  return e;
}
// Registered at run time, so not SYSCTL_PROC: built XNU_KERNEL_PRIVATE, that marks the oid CTLFLAG_PERMANENT and
// sysctl_register_oid panics on it ("Use sysctl_register_oid_early", m4-ios27-a-gov). _MANUAL leaves the flag (and the startup
// hook) off; debug is an extensible node, so a run-time oid may hang there.
SYSCTL_OID_MANUAL (_debug, OID_AUTO, s9con, CTLTYPE_OPAQUE | CTLFLAG_RW | CTLFLAG_LOCKED | CTLFLAG_MASKED, nullptr, 0,
                   s9conSysctl, "S", "the live console ring (Sdm845UfsProbe.cpp)");

// Screenshots (2026-11-28, the display work): sysctl debug.s9fb reads the panel's scanout buffer (the GOP framebuffer that
// LegacyDisplayProbe.cpp's NativeLegacyDisplay copies every accepted swap into), so the debug shell's s9shot and the Mac's
// fb-shot.sh make a PNG of what the panel shows, with no photo. Read only. The call takes { first, step } as its new value:
// every step-th pixel of every step-th row (step 1, 2, 4 or 8), from pixel `first` of that smaller image in row order. It
// returns { width, height, step, first, frames } (the image's size, and LegacyDisplayProbe's copy count, so two reads of one
// shot can be told from a new frame) and then up to 64 KiB of 32-bit pixels as the framebuffer holds them (B, G, R, x).
extern "C" volatile uint64_t native_legacy_gop_virtual, native_legacy_gop_bytes;
extern "C" volatile uint32_t native_legacy_gop_width, native_legacy_gop_height;
extern volatile uint64_t native_legacy_copy_n;
// With direct scanout (dpu-scanout=2) the panel shows the compositor's surface, not the GOP buffer: GopFramebuffer draws the surface
// on screen into the GOP buffer for a shot, and its flips count as frames (native_legacy_direct[0]; dpu3 read black and "frame 0").
extern "C" void native_legacy_direct_snapshot (void) __attribute__((weak_import));
extern "C" volatile uint32_t native_legacy_direct[14] __attribute__((weak_import));
static int s9fbSysctl (struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  if (proc_suser (current_proc ())) return EPERM;   // root's debug shell alone
  struct { uint64_t first; uint32_t step, pad; } in = { 0, 2, 0 };
  struct { uint32_t width, height, step, pad; uint64_t first, frames; } hdr = {};
  constexpr uint32_t kChunk = 65536;
  if (req->newptr != USER_ADDR_NULL) {
    if (req->newlen != sizeof (in)) return EINVAL;
    const int e = SYSCTL_IN (req, &in, sizeof (in));
    if (e) return e;
  }
  if (req->oldptr == USER_ADDR_NULL) {
    req->oldidx = sizeof (hdr) + kChunk;
    return 0;
  }
  const uint32_t w = native_legacy_gop_width, h = native_legacy_gop_height;
  const volatile uint32_t *fb = reinterpret_cast<const volatile uint32_t *> (native_legacy_gop_virtual);
  if (!fb || !w || !h || native_legacy_gop_bytes < uint64_t (w) * h * 4) return ENODEV;
  if (in.step != 1 && in.step != 2 && in.step != 4 && in.step != 8) return EINVAL;
  const uint64_t stride = native_legacy_gop_bytes / h / 4;   // pixels per row, as the monitor reads it
  hdr.width = w / in.step;
  hdr.height = h / in.step;
  hdr.step = in.step;
  hdr.first = in.first;
  hdr.frames = native_legacy_copy_n + (&native_legacy_direct ? native_legacy_direct[0] : 0);
  if (in.first == 0 && &native_legacy_direct_snapshot) native_legacy_direct_snapshot ();   // a no-op unless direct scanout is on
  const uint64_t total = uint64_t (hdr.width) * hdr.height;
  const size_t room = req->oldlen > sizeof (hdr) ? req->oldlen - sizeof (hdr) : 0;
  uint64_t count = room / 4 < kChunk / 4 ? room / 4 : kChunk / 4;
  if (in.first >= total) count = 0;
  else if (count > total - in.first) count = total - in.first;
  uint32_t *tmp = static_cast<uint32_t *> (IOMallocData (kChunk));
  if (!tmp) return ENOMEM;
  // 32-bit loads one at a time: the buffer is mapped as device memory, where pair or unaligned loads fault
  for (uint64_t i = 0; i < count; i++) {
    const uint64_t p = in.first + i, y = p / hdr.width * in.step, x = p % hdr.width * in.step;
    tmp[i] = fb[y * stride + x];
  }
  int e = SYSCTL_OUT (req, &hdr, sizeof (hdr));
  if (!e && count) e = SYSCTL_OUT (req, tmp, count * 4);
  IOFreeData (tmp, kChunk);
  return e;
}
// Frame times (2026-12-11, the scroll measurement): sysctl debug.s9swapring reads GopFramebuffer's swap ring (NativeLegacyDisplay.cpp
// native_legacy_ring: 65,536 events, each { microseconds since boot, event << 56 | ... }; events 1 validated, 2 fence wait begun, 3 fence
// passed, 4 flipped, 5 latched, 6 retired, 7 offered to the GPU copy, 8 blank). The call takes { first } (an event number; 0 for the
// newest only) as its new value and returns { count, cap, first, n, now_us } then up to 4096 events from first on (or from the oldest
// the ring still holds). Read only; s9frames on the phone turns it into frame intervals.
extern "C" volatile uint64_t (*native_legacy_ring)[2] __attribute__ ((weak_import));
extern "C" volatile uint32_t native_legacy_ring_cap __attribute__ ((weak_import));
extern "C" volatile uint32_t native_legacy_ring_count __attribute__ ((weak_import));
static int s9swapringSysctl (struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  if (proc_suser (current_proc ())) return EPERM;   // root's debug shell alone
  struct { uint64_t first; } in = { 0 };
  struct { uint32_t count, cap; uint64_t first, n, now_us; } hdr = {};
  constexpr uint32_t kMax = 4096;
  if (req->newptr != USER_ADDR_NULL) {
    if (req->newlen != sizeof (in)) return EINVAL;
    const int e = SYSCTL_IN (req, &in, sizeof (in));
    if (e) return e;
  }
  if (req->oldptr == USER_ADDR_NULL) {
    req->oldidx = sizeof (hdr) + kMax * 16;
    return 0;
  }
  if (!&native_legacy_ring || !&native_legacy_ring_cap || !&native_legacy_ring_count || !native_legacy_ring || !native_legacy_ring_cap)
    return ENODEV;
  const uint32_t cap = native_legacy_ring_cap, count = native_legacy_ring_count;
  uint64_t ns = 0;
  absolutetime_to_nanoseconds (mach_absolute_time (), &ns);
  hdr.count = count;
  hdr.cap = cap;
  hdr.now_us = ns / 1000;
  uint64_t first = in.first ? in.first : count;
  const uint64_t oldest = count > cap ? uint64_t (count) - cap : 0;
  if (first < oldest) first = oldest;
  if (first > count) first = count;
  const size_t room = req->oldlen > sizeof (hdr) ? (req->oldlen - sizeof (hdr)) / 16 : 0;
  uint64_t n = uint64_t (count) - first;
  if (n > kMax) n = kMax;
  if (n > room) n = room;
  hdr.first = first;
  hdr.n = n;
  uint64_t *tmp = static_cast<uint64_t *> (IOMallocData (kMax * 16));
  if (!tmp) return ENOMEM;
  for (uint64_t i = 0; i < n; i++) {
    const volatile uint64_t *at = native_legacy_ring[(first + i) & (cap - 1)];
    tmp[i * 2] = at[0];
    tmp[i * 2 + 1] = at[1];
  }
  int e = SYSCTL_OUT (req, &hdr, sizeof (hdr));
  if (!e && n) e = SYSCTL_OUT (req, tmp, n * 16);
  IOFreeData (tmp, kMax * 16);
  return e;
}
SYSCTL_OID_MANUAL (_debug, OID_AUTO, s9swapring, CTLTYPE_OPAQUE | CTLFLAG_RW | CTLFLAG_LOCKED | CTLFLAG_MASKED, nullptr, 0,
                   s9swapringSysctl, "S", "the display's swap ring, read only (Sdm845UfsProbe.cpp)");
static int s9bootSysctl (struct sysctl_oid *, void *, int, struct sysctl_req *req)
{
  if (proc_suser (current_proc ())) return EPERM;   // root's debug shell alone
  return SYSCTL_OUT (req, gBootToken, strlen (gBootToken) + 1);
}
SYSCTL_OID_MANUAL (_debug, OID_AUTO, s9boot, CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_LOCKED, nullptr, 0, s9bootSysctl, "A",
                   "this boot's token for run requests (Sdm845UfsProbe.cpp, endAsked)");

SYSCTL_OID_MANUAL (_debug, OID_AUTO, s9fb, CTLTYPE_OPAQUE | CTLFLAG_RW | CTLFLAG_LOCKED | CTLFLAG_MASKED, nullptr, 0,
                   s9fbSysctl, "S", "the panel's scanout buffer, read only (Sdm845UfsProbe.cpp)");

// B3 (2026-11-28): debugserver quits unless sysctl security.mac.amfi.developer_mode_status is 1 ("Developer mode must be
// enabled to use debugserver"), and this phone has no Settings path to turn it on. s9devmode=1 (the debug entries only) sets
// it the way AMFI's own toggle does, once AMFI is up (this runs from Sdm845UfsBlock::start, well after early security init).
static void s9DevModeStart (void)
{
  int on = 0;
  if (!PE_parse_boot_argn ("s9devmode", &on, sizeof (on)) || on != 1) return;
  const bool before = developer_mode_state ();
  if (!before) enable_developer_mode ();
  IOLog ("s9devmode: developer mode %d -> %d\n", int (before), int (developer_mode_state ()));
}

void s9LiveStart (void)
{
  static bool done;
  if (done) return;
  done = true;
  sysctl_register_oid (&sysctl__debug_s9fb);   // screenshots, whatever s9con= says
  sysctl_register_oid (&sysctl__debug_s9boot);
  sysctl_register_oid (&sysctl__debug_s9swapring);   // frame times
  int mib = 8;
  PE_parse_boot_argn ("s9con", &mib, sizeof (mib));
  if (mib <= 0 || mib > 64) {
    IOLog ("s9con: off\n");
    return;
  }
  const uint32_t cap = uint32_t (mib) << 20;
  char *buf = static_cast<char *> (IOMallocData (cap));
  if (!buf) {
    IOLog ("s9con: no %d MiB for the ring\n", mib);
    return;
  }
  s9_live_attach (buf, cap);
  sysctl_register_oid (&sysctl__debug_s9con);
  uint64_t from = 0, total = 0, lo = 0, hi = 0;
  char none;
  s9_live_read (&from, 0, &none, 0, &total, &lo, &hi);
  IOLog ("s9con: %d MiB ring attached at console byte %llu (lost %llu-%llu); sysctl debug.s9con\n", mib, total, lo, hi);
}

bool Sdm845UfsBlock::start (IOService *provider)
{
  int enabled = 0;
  if (!PE_parse_boot_argn ("s9ufsblock", &enabled, sizeof (enabled)) || !enabled) return false;
  if (!storageAbiMatches ()) return false;
  if (!IOBlockStorageDevice::start (provider)) return false;
  s9LiveStart ();
  s9DevModeStart ();
  IOLog ("s9ufsblock: start\n");
  int perf = 0;
  if (PE_parse_boot_argn ("s9ufsperf", &perf, sizeof (perf)) && perf == 3) cs_native4k_workers = 1;
  cpuFreq ();
  native_s9_therm_start ();   // its own thread: the temperatures, the thermal limit and the load governor
  native_s9_batt_start ();    // its own thread: the MAX77705 battery readings, and the IOPMPowerSource
  native_s9_wifi_start ();    // its own thread, with s9wifi only: PCIe0 and the BCM4361
#ifdef S9_OWNER_VOLUMES_24B156
  native_s9_cam_start ();     // its own thread, with s9cam only: the front camera's power, clocks and ID
#endif
  uint32_t count = adoptHost ();
  if (!count || !(gate = IOLockAlloc ())) {
    IOLog ("s9ufsblock: no LUN 0\n");
    releaseHost ();
    return false;
  }
  blocks = count;
  gHost.quiet = true;
  queueOn ();
  IOLog ("s9ufsblock: LUN 0, %llu blocks of 4096 bytes, read only\n", blocks);
  // s9datapart=1 and s9datalog=1 used GPT #32 "unixnu-data" (iPadOS 17's Data, and later the UFS log window). #32 was removed on
  // 2026-11-28 (#30 grew into its space), so neither is honoured: iOS 27 keeps Data in #30's container, and the log is pmsg's.
  unsigned keep = 0;
  if ((PE_parse_boot_argn ("s9datapart", &keep, sizeof (keep)) && keep) || (PE_parse_boot_argn ("s9datalog", &keep, sizeof (keep)) && keep))
    IOLog ("s9data: s9datapart and s9datalog are retired with #32 unixnu-data; ignored\n");
  unsigned rootWrite = 0;
  if (PE_parse_boot_argn ("s9rootwrite", &rootWrite, sizeof (rootWrite)) && rootWrite) {
    uint64_t first = 0, end = 0;
    bool found = findPartition ("unixnu", &first, &end);
    uint64_t sysFirst = 0, sysEnd = 0;
    bool sys = findPartition ("unixnu-sysos", &sysFirst, &sysEnd);
    // Past userdata (#29 ends at block 8264447), before the backup GPT, at least 1 GiB, and not over #31 unixnu-sysos (the SystemOS
    // cryptex, read only). Since the 2026-11-28 re-layout #31 is 8264448-9772799 and #30 runs from 9772800 to the last usable block.
    if (found && first > 8264447 && end < count - 6 && end - first + 1 >= 262144 && !(sys && first <= sysEnd && end >= sysFirst)) {
      gRootFirst = first;
      gRootEnd = end;
      gRootKeepAuth = rootWrite == 2;
      IOLog ("s9ufsblock: root partition unixnu %llu-%llu writable (s9rootwrite=%u%s); the rest of LUN 0 stays read only\n", first, end,
             rootWrite, gRootKeepAuth ? ": the owner root is still accepted" : "");
    } else {
      IOLog ("s9ufsblock: no usable unixnu partition for s9rootwrite (found %d, %llu-%llu); LUN 0 stays read only\n", found, first, end);
    }
  }
  {
    uint64_t first = 0, end = 0;
    if (findPartition ("misc", &first, &end, true) && end - first + 1 == 256 && end < 8264447) {
      gMiscReq = end;
      gLun0Lock = gate;
      IOLog ("s9ufsblock: reboot requests in misc's last block (%llu); the rest of misc stays read only\n", gMiscReq);
    } else {
      IOLog ("s9ufsblock: no 1 MiB misc partition (found %llu-%llu); reboot requests in DRAM only\n", first, end);
    }
  }
  registerService ();
  thread_t thread;
  if (kernel_thread_start (mediaMain, nullptr, &thread) == KERN_SUCCESS) thread_deallocate (thread);
  if (kernel_thread_start (wdogMain, nullptr, &thread) == KERN_SUCCESS) thread_deallocate (thread);
  startDataBlock (provider, this);
  // Sdm845GpuProbe.cpp (s9gpu=), after the Data block so its risky reads can copy the log to UFS first
  // (native_s9_ufs_log_flush): m4-gpu9's watchdog thread never copied it while the probe ran here
  native_s9_usb_probe ();   // read only, so before the GPU's
  native_s9_usb_start ();   // its own thread, which waits 3 s
  native_s9_buttons_start ();   // its own thread, which waits 5 s, then polls the PMIC's keys
  native_s9_gpu_probe ();
  return true;
}

IOReturn Sdm845UfsBlock::doAsyncReadWrite (IOMemoryDescriptor *buffer, UInt64 block, UInt64 count,
                                           IOStorageAttributes *, IOStorageCompletion *completion)
{
  if (!buffer || !completion || !completion->action || !count || block >= blocks || count > blocks - block ||
      buffer->getLength () < count * 4096) return kIOReturnBadArgument;
  if (ram) {
    // The Data RAM disk: a copy under its own lock, writes included
    IOByteCount bytes = IOByteCount (count * 4096), moved;
    IOLockLock (gate);
    if (buffer->getDirection () == kIODirectionIn)
      moved = buffer->writeBytes (0, ram + block * 4096, bytes);
    else
      moved = buffer->readBytes (0, ram + block * 4096, bytes);
    IOLockUnlock (gate);
    completion->action (completion->target, completion->parameter, moved == bytes ? kIOReturnSuccess : kIOReturnIOError, moved);
    return kIOReturnSuccess;
  }
  if (part && buffer->getDirection () == kIODirectionIn && count * 4096 <= kQData && queueOn ()) {
    // A small read of the UFS Data disk: a queued slot, beside the others, without LUN 0's lock
    const uint64_t start = mach_absolute_time ();
    const bool ok = queuedRead (uint32_t (base + block), uint32_t (count), buffer, 0);
    if (!ok) IOLog ("s9data: queued read of %llu blocks at %llu failed\n", count, base + block);
    countRead (count, ok ? count : 0, start, true);
    completion->action (completion->target, completion->parameter, ok ? kIOReturnSuccess : kIOReturnIOError, ok ? count * 4096 : 0);
    return kIOReturnSuccess;
  }
  if (part) {
    // The UFS Data disk: block + base on LUN 0, up to kDataMax a command, under LUN 0's lock
    const bool in = buffer->getDirection () == kIODirectionIn;
    uint64_t done = 0;
    IOReturn status = kIOReturnSuccess;
    IOLockLock (gate);
    while (done < count) {
      uint32_t n = count - done < kDataMax / 4096 ? uint32_t (count - done) : kDataMax / 4096;
      const uint32_t lba = uint32_t (base + block + done);
      bool ok;
      if (in) {
        ok = read4k (lba, n);
        const uint8_t *from = gHost.virt + kData;
        if (ok && gHost.data) { cacheInvalidate (gHost.data, n * 4096ULL); from = gHost.data; }
        ok = ok && buffer->writeBytes (done * 4096, from, n * 4096ULL) == n * 4096ULL;
      } else {
        ok = buffer->readBytes (done * 4096, gHost.virt + kData, n * 4096ULL) == n * 4096ULL && write4k (lba, n);
      }
      if (!ok) {
        IOLog ("s9data: %s of %u blocks at %u failed\n", in ? "read" : "write", n, lba);
        status = kIOReturnIOError;
        break;
      }
      done += n;
    }
    IOLockUnlock (gate);
    completion->action (completion->target, completion->parameter, status, done * 4096);
    return kIOReturnSuccess;
  }
  if (buffer->getDirection () != kIODirectionIn) {
    // A write of LUN 0: inside the root partition only (s9rootwrite=1), up to kDataMax a command, under LUN 0's lock
    if (!writeAllowed (block, count)) {
      IOLog ("s9ufsblock: write of %llu blocks at %llu refused: outside the root partition\n", count, block);
      return kIOReturnNotWritable;
    }
    uint64_t done = 0;
    IOReturn status = kIOReturnSuccess;
    IOLockLock (gate);
    while (done < count) {
      const uint32_t n = count - done < kDataMax / 4096 ? uint32_t (count - done) : kDataMax / 4096;
      const uint32_t lba = uint32_t (block + done);
      if (buffer->readBytes (done * 4096, gHost.virt + kData, n * 4096ULL) != n * 4096ULL || !write4k (lba, n)) {
        IOLog ("s9ufsblock: write of %u blocks at %u failed\n", n, lba);
        status = kIOReturnIOError;
        break;
      }
      done += n;
    }
    if (!gRootWrites && done) IOLog ("s9ufsblock: first write to the root partition: %llu blocks at %llu\n", done, block);
    gRootWrites = gRootWrites + done;
    IOLockUnlock (gate);
    completion->action (completion->target, completion->parameter, status, done * 4096);
    return kIOReturnSuccess;
  }
  if (count * 4096 <= kQData && !(gPartEnd && block <= gPartEnd && block + count > gPartFirst) && queueOn ()) {
    // A small read of LUN 0 outside the Data partition: a queued slot, without the lock
    const uint64_t start = mach_absolute_time ();
    const bool ok = queuedRead (uint32_t (block), uint32_t (count), buffer, 0);
    if (!ok) {
      IOLog ("s9ufsblock: queued read of %llu blocks at %llu failed\n", count, block);
      OSIncrementAtomic (reinterpret_cast<volatile SInt32 *> (&gReadErrors));
    }
    countRead (count, ok ? count : 0, start, false);
    completion->action (completion->target, completion->parameter, ok ? kIOReturnSuccess : kIOReturnIOError, ok ? count * 4096 : 0);
    return kIOReturnSuccess;
  }
  OSIncrementAtomic (&gReadWaiters);
  IOLockLock (gate);
  OSDecrementAtomic (&gReadWaiters);
  gReadBusySince = mach_absolute_time ();
  gReadLastBlock = block;
  gReadLastCount = count;
  uint64_t done = 0;
  IOReturn status = kIOReturnSuccess;
  while (done < count) {
    uint32_t n = count - done < kDataMax / 4096 ? uint32_t (count - done) : kDataMax / 4096;
    const uint64_t at = block + done;
    // The Data partition reads as zeros here (it belongs to the Data device): stop a request at its start, and
    // zero-fill the part inside it
    if (gPartEnd && at < gPartFirst && at + n > gPartFirst) n = uint32_t (gPartFirst - at);
    if (gPartEnd && at >= gPartFirst && at <= gPartEnd) {
      if (at + n > gPartEnd + 1) n = uint32_t (gPartEnd + 1 - at);
      static const uint8_t kZero[4096] = {};
      bool zeroed = true;
      for (uint32_t i = 0; i < n && zeroed; i++) zeroed = buffer->writeBytes ((done + i) * 4096, kZero, 4096) == 4096;
      if (!zeroed) { status = kIOReturnIOError; break; }
      done += n;
      continue;
    }
    bool ok = read4k (uint32_t (block + done), n);
    const uint64_t copyStart = mach_absolute_time ();
    const uint8_t *from = gHost.virt + kData;
    if (ok && gHost.data) { cacheInvalidate (gHost.data, n * 4096ULL); from = gHost.data; }
    ok = ok && buffer->writeBytes (done * 4096, from, n * 4096ULL) == n * 4096ULL;
    gCopyTicks = gCopyTicks + (mach_absolute_time () - copyStart);
    gCopyBytes = gCopyBytes + n * 4096ULL;
    if (!ok) {
      IOLog ("s9ufsblock: read of %u blocks at %llu failed\n", n, block + done);
      status = kIOReturnIOError;
      gReadErrors = gReadErrors + 1;
      break;
    }
    done += n;
  }
  countRead (count, done, gReadBusySince, false);
  gReadBusySince = 0;
  IOLockUnlock (gate);
  completion->action (completion->target, completion->parameter, status, done * 4096);
  return kIOReturnSuccess;
}


// The UFS driver's state for Sdm845Thermal.cpp's black box (s9box, 2026-12-03), from software counters only (no register
// reads, so it is safe whatever the host's state): out[0] commands completed, out[1] block-layer reads, out[2] bit 0 the
// driver broken, bits 1-7 the queued slots in use, bits 8-15 threads waiting for LUN 0's lock, bits 16-31 how long LUN 0's
// read in progress has held it, in ms (0 none, 65535 at most), out[3] commands seen complete only after their deadline.
// The thermal thread's every tick: feed the watchdog if the feeder should be feeding and hasn't for over 6 s
extern "C" void native_wdog_rescue (void)
{
  const uintptr_t wdt = gWdt;
  const uint64_t fed = gWdogFedAt;
  if (!gWdogActive || !wdt || !fed) return;
  // Never past what the feeder itself would do: s9wdog's limit, the Mac's end or reboot request (the checker thread sees those
  // even while the feeder is stuck; a reboot then ends in Lineage, without the mailbox), or a test's stop time
  const uint64_t now = mach_absolute_time ();
  uint64_t up = 0, ns = 0;
  absolutetime_to_nanoseconds (now - gWdogStart, &up);
  if (up / 1000000000ULL >= gWdogSeconds || __atomic_load_n (&gEndAsked, __ATOMIC_ACQUIRE) ||
      __atomic_load_n (&gRebootAsked, __ATOMIC_ACQUIRE) || (gWdogStopAt && now >= gWdogStopAt)) return;
  absolutetime_to_nanoseconds (now - fed, &ns);
  if (ns < 6000000000ULL) return;
  *reinterpret_cast<volatile uint32_t *> (wdt + kWdtRst) = 1;
  gWdogRescues = gWdogRescues + 1;
}

extern "C" void native_ufs_box (uint32_t out[4])
{
  out[0] = uint32_t (gCmds);
  out[1] = uint32_t (gReads);
  const uint32_t qBusy = gQOn > 0 ? (~gQFree & 0xfeU) : 0;
  const SInt32 waiters = gReadWaiters;
  const uint64_t since = gReadBusySince;
  uint64_t ms = 0;
  if (since) {
    const uint64_t now = mach_absolute_time ();
    if (now > since) absolutetime_to_nanoseconds (now - since, &ms);
    ms = ms / 1000000 + 1;
    if (ms > 65535) ms = 65535;
  }
  out[2] = (gHost.broken ? 1U : 0U) | qBusy | (uint32_t (waiters < 0 ? 0 : waiters > 255 ? 255 : waiters) << 8) | (uint32_t (ms) << 16);
  // out[3] (2026-12-03, was gLate, which the box never used): how long ago the watchdog was fed, in 0.2 s units up to 255
  // (51 s; 255 also when it never was)
  const uint64_t now = mach_absolute_time ();
  auto age = [now] (uint64_t at) -> uint32_t {
    if (!at || now < at) return 255;
    uint64_t n = 0;
    absolutetime_to_nanoseconds (now - at, &n);
    n /= 200000000ULL;
    return n > 255 ? 255 : uint32_t (n);
  };
  // bits 7:0 the feeder's age, 11:8 its phase (gWdogPhase), 15:12 the thermal thread's rescues (capped at 15)
  out[3] = age (gWdogFedAt) | ((gWdogPhase & 0xf) << 8) | ((gWdogRescues > 15 ? 15U : gWdogRescues) << 12);
}
