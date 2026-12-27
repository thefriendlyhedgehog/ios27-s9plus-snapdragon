/** @file
  RtLogDxe: what an OS does with UEFI after ExitBootServices, read back from
  Lineage.

  Once an OS loader calls ExitBootServices, UEFI prints nothing more, and
  Windows draws nothing until its kernel is well under way. This driver logs
  ExitBootServices, SetVirtualAddressMap (which Windows' loader calls just
  before it starts the kernel) and every runtime service call after them,
  with the time since power-on, into Lineage's pmsg area of ramoops. The
  format is linux-s9plus's s9-pmsg-save's: a 4.9 pmsg header at 0xA13C0000,
  1012 bytes of padding, then each 1 KiB block twice, since a reset loses
  every 1 KiB block whose address has bit 10 set. Lineage then lists it as
  /sys/fs/pstore/pmsg-ramoops-0, and linux-s9plus/debug/pmsg-unpack.py puts
  the copies back together.

  The area is runtime data in UEFI's memory map (MemoryMapLib), so an OS
  maps it for runtime calls and keeps it mapped after SetVirtualAddressMap.

  Before ExitBootServices it logs only the other drivers' DEBUG errors and
  ASSERTs, which otherwise reach only the screen (it hooks the status code
  router, and APRIORI.inc loads it just after the CPU, GIC and timer
  drivers, ahead of Qualcomm's), until ExitBootServices.

  To find where a loader stops after ExitBootServices, it also logs the
  loader's image range and the CPU's MMU and vector registers on the way
  in, and takes over UEFI's handlers for synchronous exceptions, FIQs and
  SErrors: one that comes back through UEFI's vectors is logged (where, why,
  which page tables) and the phone resets through PSCI, so U-Boot's marker
  brings Lineage back with no hands.

  For a loader that hangs with no exception, it arms the APSS watchdog at
  ExitBootServices: unless something pets it, it bites after
  WATCHDOG_SECONDS, a warm reset that keeps this log (as linux-s9plus's
  freeze tests use it), and U-Boot's marker brings Lineage back. Not for a
  Linux kernel, which runs its own watchdog driver, or the watchdog would
  reset a Linux that doesn't. A loader that gets as far as calling
  SetVirtualAddressMap is handing over to its kernel, which knows nothing of
  the watchdog, so this driver stops it once that call returns, at the
  page's new address: the watchdog's page is runtime MMIO for that. (Windows'
  loader makes the call in an address space of its own that maps only
  runtime code and data, so the watchdog can't be reached before then.)
  A build with WATCHDOG=<seconds> (build.sh, which writes RtWatchdog.h)
  arms it for that long instead and leaves it running into the OS, for
  test boots of an installed Windows: a kernel that hangs, or one that
  runs, resets the phone after that long. The count is written and read
  back before the watchdog is enabled; one the counter can't hold falls
  back to the usual WATCHDOG_SECONDS, stopped at SetVirtualAddressMap.

  WinPE was reset by a watchdog bite about 20 minutes in (Samsung's reset
  summary: SECURE_WATCHDOG; Qualcomm's Windows drivers have a HAL
  extension that pets the APSS watchdog, which Napali's CSRT describes).
  So once SetVirtualAddressMap has returned, every GetTime, GetVariable,
  GetNextVariableName and SetVariable call checks the APSS watchdog: if
  something has it running, it's petted, and the first time that's logged
  with its counts. (Not in a WATCHDOG= build, whose own watchdog has to
  bite.) A WinPE that reads a variable every few minutes keeps it fed.

  To find where Windows' loader stops, a build with MARK=<RVA> (build.sh,
  which writes RtMark.h) writes a marker over winload's code at that RVA
  as winload calls ExitBootServices, found from the address the call
  returns to. (The Kernel Errata Patcher's own patches to winload don't
  always land: it can patch winload before winload has finished copying
  itself.) The marker loads the firmware's MAIR_EL1, TCR_EL1 and TTBR0_EL1
  (UEFI's page tables map RAM one to one, and winload runs its code at its
  physical address), writes "!S9MARK\n" into the last 8 bytes of this log's
  first 1 KiB block and its copy (0xA13C07F8, and 0xA13C0BF8, which
  survives a reset), with what winload had in the 48 bytes before the copy:
  VBAR_EL1, SCTLR_EL1, PAR_EL1 after an AT S1E1R of x15 (is the target of a
  call through x15 about to be made mapped?), x15, TTBR0_EL1, and PAR_EL1
  after an AT S1E1R of this log's address,
  cleans them to RAM and resets the phone
  through PSCI. A run that never gets there ends in the watchdog, with no
  marker. (The first version turned the MMU off instead; those runs never
  reached the marker, but they hung earlier for other reasons, so whether
  turning the MMU off works after ExitBootServices is untested.)
**/

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Guid/MemoryAttributesTable.h>
#include <Protocol/Cpu.h>
#include <Protocol/LoadedImage.h>
#include <Guid/StatusCodeDataTypeDebug.h>
#include <Protocol/MemoryAttribute.h>
#include <Protocol/ReportStatusCodeHandler.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/IoLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

#include "RtMark.h"
#include "RtWatchdog.h"

// Lineage's (4.9) pmsg zone: the last 256 KiB of ramoops at 0xA1300000
#define PMSG_BASE     0xA13C0000ULL
#define PMSG_SIZE     SIZE_256KB
#define PMSG_PAD      1012          // header (12 bytes) + padding = 1 KiB
#define LOG_MAX       SIZE_64KB     // 128 KiB of doubled blocks
// The log's last 2 KiB are kept for the lines that end a run (a reset, an
// exception, a watchdog found running), which come after WinPE's own
// variable walks have filled the rest
#define LOG_KEPT      SIZE_2KB

#define PSCI_SYSTEM_RESET  0x84000009

// The APSS watchdog (Linux's qcom,kpss-wdt layout), clocked at 32768 Hz
#define WDT_BASE           0x17980000ULL
#define WDT_RST            0x04
#define WDT_EN             0x08
#define WDT_STS            0x0C
#define WDT_BARK_TIME      0x10
#define WDT_BITE_TIME      0x14
#define WDT_HZ             32768
// The bark and bite counts are 20 bits, so at most 31 s
#define WATCHDOG_SECONDS   30

// GICv3: the distributor (SPIs) and CPU 0's redistributor SGI frame (SGIs
// and PPIs, the timers among them)
#define GICD_BASE          0x17A00000ULL
#define GICR_SGI_BASE      0x17A70000ULL
#define GIC_ISENABLER      0x100
#define GIC_ISPENDR        0x200

// An arm64 Linux kernel's image header has this at offset 0x38
#define LINUX_ARM64_MAGIC  SIGNATURE_32 ('A', 'R', 'M', 0x64)

// WinPE 26H2's winload.efi: ExitBootServices returns to this RVA, where
// the code starts with this instruction (cmp w19, #1)
#define WINLOAD_EBS_RETURN_RVA   0x17534
#define WINLOAD_EBS_RETURN_CODE  0x7100067F

// HypProbe logs through GetVariable with this GUID (its HYP_PROBE_GUID)
STATIC EFI_GUID  mHypProbeGuid = {
  0x3c5e8a41, 0x7b2d, 0x4f96, { 0xa1, 0x0e, 0x5d, 0x93, 0xc2, 0x47, 0xb8, 0x16 }
};

#define READ_SYSREG(Name)  ({ UINT64 _V; __asm__ volatile ("mrs %0, " #Name : "=r" (_V)); _V; })

// Windows' variable test (MsVariablesSupportedTest) and its LSA settings
STATIC EFI_GUID  mMsVariablesTestGuid = {
  0x77FA9ABD, 0x0359, 0x4D32, { 0xBD, 0x60, 0x28, 0xF4, 0xE7, 0x8F, 0x78, 0x4B }
};

// Windows' bugcheck variables (BugCheckCode, BugCheckParameter1, ...):
// the kernel reads them as it crashes and writes the stop code only into
// those that exist, which on phones the firmware makes; see LogGetVariable
STATIC EFI_GUID  mBugCheckGuid = {
  0xBA57E015, 0x65B3, 0x4C3C, { 0xB2, 0x74, 0x65, 0x91, 0x92, 0xF6, 0x99, 0xE3 }
};

STATIC volatile UINT8  *mPmsg = (volatile UINT8 *)(UINTN)PMSG_BASE;
STATIC UINTN           mLen;
STATIC UINTN           mLimit = LOG_MAX - LOG_KEPT;
STATIC BOOLEAN         mStarted;
STATIC EFI_EVENT       mExitBootServicesEvent;
STATIC EFI_EVENT       mVirtualAddressChangeEvent;
STATIC EFI_EVENT       mReadyToBootEvent;
STATIC EFI_RSC_HANDLER_PROTOCOL  *mRsc;

STATIC EFI_GET_TIME                     mGetTime;
STATIC EFI_SET_TIME                     mSetTime;
STATIC EFI_GET_WAKEUP_TIME              mGetWakeupTime;
STATIC EFI_SET_WAKEUP_TIME              mSetWakeupTime;
STATIC EFI_GET_VARIABLE                 mGetVariable;
STATIC EFI_GET_NEXT_VARIABLE_NAME       mGetNextVariableName;
STATIC EFI_SET_VARIABLE                 mSetVariable;
STATIC EFI_GET_NEXT_HIGH_MONO_COUNT     mGetNextHighMonotonicCount;
STATIC EFI_RESET_SYSTEM                 mResetSystem;
STATIC EFI_UPDATE_CAPSULE               mUpdateCapsule;
STATIC EFI_QUERY_CAPSULE_CAPABILITIES   mQueryCapsuleCapabilities;
STATIC EFI_QUERY_VARIABLE_INFO          mQueryVariableInfo;
STATIC EFI_SET_VIRTUAL_ADDRESS_MAP      mSetVirtualAddressMap;
STATIC EFI_EXIT_BOOT_SERVICES           mExitBootServices;
STATIC EFI_CPU_ARCH_PROTOCOL            *mCpu;
STATIC BOOLEAN                          mWatchdogArmed;
STATIC BOOLEAN                          mWatchdogKept;
STATIC BOOLEAN                          mVirtual;
STATIC BOOLEAN                          mWatchdogSeen;
STATIC CHAR8                            mPrev[2][160];
STATIC UINTN                            mRepeats;
STATIC volatile UINT8                   *mWdt = (volatile UINT8 *)(UINTN)WDT_BASE;

// Milliseconds since power-on, from the generic timer
STATIC
UINT64
Now (
  VOID
  )
{
  UINT64  Count;
  UINT64  Freq;

  __asm__ volatile ("isb; mrs %0, cntvct_el0" : "=r" (Count));
  __asm__ volatile ("mrs %0, cntfrq_el0" : "=r" (Freq));
  return (Freq != 0) ? DivU64x64Remainder (MultU64x32 (Count, 1000), Freq, NULL) : Count;
}

// 4.9's pmsg header: signature, start, size (padding plus doubled blocks)
STATIC
VOID
WriteHeader (
  VOID
  )
{
  UINT32  Header[3];

  Header[0] = SIGNATURE_32 ('D', 'B', 'G', 'C');
  Header[1] = 0;
  Header[2] = (UINT32)(PMSG_PAD + 2 * ALIGN_VALUE (mLen, SIZE_1KB));
  CopyMem ((VOID *)mPmsg, Header, sizeof (Header));
  WriteBackDataCacheRange ((VOID *)mPmsg, sizeof (Header));
}

STATIC
VOID
Append (
  IN CONST CHAR8  *Text,
  IN UINTN        Len
  )
{
  UINTN           Start;
  UINTN           Index;
  volatile UINT8  *Block;

  Start = mLen;
  for (Index = 0; Index < Len && mLen < mLimit; Index++, mLen++) {
    // Byte n goes to 0x400 + 2048 * (n / 1024) + n % 1024, and 1 KiB later
    Block       = mPmsg + SIZE_1KB + 2 * SIZE_1KB * (mLen / SIZE_1KB) + mLen % SIZE_1KB;
    Block[0]    = Text[Index];
    Block[SIZE_1KB] = Text[Index];
  }

  if (mLen == Start) {
    return;
  }

  WriteBackDataCacheRange (
    (VOID *)(mPmsg + SIZE_1KB + 2 * SIZE_1KB * (Start / SIZE_1KB)),
    2 * SIZE_1KB * ((mLen - 1) / SIZE_1KB - Start / SIZE_1KB + 1)
    );
  WriteHeader ();
}

STATIC
VOID
Log (
  IN CONST CHAR8  *Format,
  ...
  )
{
  VA_LIST  Args;
  CHAR8    Text[160];
  CHAR8    Line[180];
  UINTN    Len;

  if (!mStarted) {
    return;
  }

  VA_START (Args, Format);
  AsciiVSPrint (Text, sizeof (Text), Format, Args);
  VA_END (Args);

  // A line the same as one of the last two only counts (winload reads db
  // and dbx, and the time, hundreds of times in turn, which once filled
  // the log before ExitBootServices); the count comes before the next
  // different line, or every 1000
  if ((AsciiStrCmp (Text, mPrev[0]) == 0) || (AsciiStrCmp (Text, mPrev[1]) == 0)) {
    if (++mRepeats < 1000) {
      return;
    }
  }

  if (mRepeats != 0) {
    Len = AsciiSPrint (Line, sizeof (Line), "%8ld   (%d more of the last two lines)\n", Now (), mRepeats);
    Append (Line, Len);
    mRepeats = 0;
  }

  if (AsciiStrCmp (Text, mPrev[0]) != 0) {
    CopyMem (mPrev[1], mPrev[0], sizeof (mPrev[0]));
    AsciiStrCpyS (mPrev[0], sizeof (mPrev[0]), Text);
  }

  Len = AsciiSPrint (Line, sizeof (Line), "%8ld %a", Now (), Text);
  Append (Line, Len);
}

// A variable's name, shortened to ASCII
STATIC
CONST CHAR8 *
Name (
  IN  CONST CHAR16  *VariableName,
  OUT CHAR8         *Buffer,
  IN  UINTN         Size
  )
{
  UINTN  Index;

  if (VariableName == NULL) {
    return "(null)";
  }

  for (Index = 0; Index + 1 < Size && VariableName[Index] != 0; Index++) {
    Buffer[Index] = (VariableName[Index] < 0x80) ? (CHAR8)VariableName[Index] : '?';
  }

  Buffer[Index] = 0;
  return Buffer;
}

// After SetVirtualAddressMap: if something runs the APSS watchdog, pet it
STATIC
VOID
PetWatchdog (
  VOID
  )
{
  if (!mVirtual || mWatchdogKept || !(MmioRead32 ((UINTN)mWdt + WDT_EN) & 1)) {
    return;
  }

  MmioWrite32 ((UINTN)mWdt + WDT_RST, 1);
  if (!mWatchdogSeen) {
    mWatchdogSeen = TRUE;
    mLimit        = LOG_MAX;
    Log (
      "watchdog found running, petted: EN %x, STS %x, BARK %x, BITE %x\n",
      MmioRead32 ((UINTN)mWdt + WDT_EN),
      MmioRead32 ((UINTN)mWdt + WDT_STS),
      MmioRead32 ((UINTN)mWdt + WDT_BARK_TIME),
      MmioRead32 ((UINTN)mWdt + WDT_BITE_TIME)
      );
    mLimit = LOG_MAX - LOG_KEPT;
  }
}

STATIC
EFI_STATUS
EFIAPI
LogGetTime (
  OUT EFI_TIME               *Time,
  OUT EFI_TIME_CAPABILITIES  *Capabilities OPTIONAL
  )
{
  EFI_STATUS  Status;

  PetWatchdog ();
  Status = mGetTime (Time, Capabilities);
  Log ("GetTime -> %r\n", Status);
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
LogSetTime (
  IN EFI_TIME  *Time
  )
{
  EFI_STATUS  Status;

  Status = mSetTime (Time);
  Log ("SetTime -> %r\n", Status);
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
LogGetWakeupTime (
  OUT BOOLEAN   *Enabled,
  OUT BOOLEAN   *Pending,
  OUT EFI_TIME  *Time
  )
{
  EFI_STATUS  Status;

  Status = mGetWakeupTime (Enabled, Pending, Time);
  Log ("GetWakeupTime -> %r\n", Status);
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
LogSetWakeupTime (
  IN BOOLEAN   Enable,
  IN EFI_TIME  *Time OPTIONAL
  )
{
  EFI_STATUS  Status;

  Status = mSetWakeupTime (Enable, Time);
  Log ("SetWakeupTime -> %r\n", Status);
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
LogGetVariable (
  IN     CHAR16    *VariableName,
  IN     EFI_GUID  *VendorGuid,
  OUT    UINT32    *Attributes OPTIONAL,
  IN OUT UINTN     *DataSize,
  OUT    VOID      *Data OPTIONAL
  )
{
  EFI_STATUS  Status;
  CHAR8       Buffer[48];
  CHAR8       Probe[96];

  // HypProbe's lines (star2qltePkg/Application/HypProbe), not a variable
  if ((VendorGuid != NULL) && CompareGuid (VendorGuid, &mHypProbeGuid)) {
    Log ("%a\n", Name (VariableName, Probe, sizeof (Probe)));
    return EFI_NOT_FOUND;
  }

  PetWatchdog ();
  Status = mGetVariable (VariableName, VendorGuid, Attributes, DataSize, Data);

  // Every bcdedit call reads every variable, which would fill the log in a
  // few dozen calls (WinPE's startnet.cmd makes hundreds): reads are left
  // out unless they fail
  if ((Status == EFI_SUCCESS) || (Status == EFI_BUFFER_TOO_SMALL)) {
    return Status;
  }

  // Nor Windows' check that variables can be written, at the start of
  // every bcdedit call (see LogSetVariable)
  if ((VendorGuid != NULL) && CompareGuid (VendorGuid, &mMsVariablesTestGuid) &&
      (StrCmp (VariableName, L"MsVariablesSupportedTest") == 0))
  {
    return Status;
  }

  // A bugcheck variable that isn't there reads as zeros, so the kernel
  // goes on to write the stop code, which LogSetVariable logs (into the
  // log's reserve: the crash may come after it's full)
  if ((Status == EFI_NOT_FOUND) && (VendorGuid != NULL) && CompareGuid (VendorGuid, &mBugCheckGuid) && (DataSize != NULL)) {
    mLimit = LOG_MAX;
    if ((Data == NULL) || (*DataSize == 0)) {
      *DataSize = sizeof (UINT64);
      Status    = EFI_BUFFER_TOO_SMALL;
    } else {
      ZeroMem (Data, *DataSize);
      if (Attributes != NULL) {
        *Attributes = EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS;
      }

      Status = EFI_SUCCESS;
    }

    Log ("GetVariable %a %g -> not there, answered %r, %d bytes\n", Name (VariableName, Buffer, sizeof (Buffer)), VendorGuid, Status, *DataSize);
    return Status;
  }

  Log ("GetVariable %a %g -> %r\n", Name (VariableName, Buffer, sizeof (Buffer)), VendorGuid, Status);
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
LogGetNextVariableName (
  IN OUT UINTN     *VariableNameSize,
  IN OUT CHAR16    *VariableName,
  IN OUT EFI_GUID  *VendorGuid
  )
{
  EFI_STATUS  Status;

  PetWatchdog ();
  Status = mGetNextVariableName (VariableNameSize, VariableName, VendorGuid);

  // Only the end of a walk (see LogGetVariable), or an error
  if (Status == EFI_SUCCESS) {
    return Status;
  }

  Log ("GetNextVariableName ->  %r\n", Status);
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
LogSetVariable (
  IN CHAR16    *VariableName,
  IN EFI_GUID  *VendorGuid,
  IN UINT32    Attributes,
  IN UINTN     DataSize,
  IN VOID      *Data
  )
{
  EFI_STATUS  Status;
  CHAR8       Buffer[48];
  CHAR8       Hex[3 * 32 + 1];
  UINTN       Index;

  PetWatchdog ();
  Status = mSetVariable (VariableName, VendorGuid, Attributes, DataSize, Data);

  // Windows' check that variables can be written, made at the start of
  // every bcdedit call (see LogGetVariable)
  if ((VendorGuid != NULL) && CompareGuid (VendorGuid, &mMsVariablesTestGuid) &&
      (StrCmp (VariableName, L"MsVariablesSupportedTest") == 0))
  {
    return Status;
  }

  Log ("SetVariable %a %g attr %x, %d bytes -> %r\n", Name (VariableName, Buffer, sizeof (Buffer)), VendorGuid, Attributes, DataSize, Status);

  // The data too, up to 32 bytes
  if ((Data != NULL) && (DataSize > 0)) {
    for (Index = 0; (Index < DataSize) && (Index < 32); Index++) {
      AsciiSPrint (Hex + 3 * Index, sizeof (Hex) - 3 * Index, " %02x", ((UINT8 *)Data)[Index]);
    }

    Log ("  data%a%a\n", Hex, (DataSize > 32) ? " ..." : "");
  }

  return Status;
}

STATIC
EFI_STATUS
EFIAPI
LogGetNextHighMonotonicCount (
  OUT UINT32  *HighCount
  )
{
  EFI_STATUS  Status;

  Status = mGetNextHighMonotonicCount (HighCount);
  Log ("GetNextHighMonotonicCount -> %r\n", Status);
  return Status;
}

STATIC
VOID
EFIAPI
LogResetSystem (
  IN EFI_RESET_TYPE  ResetType,
  IN EFI_STATUS      ResetStatus,
  IN UINTN           DataSize,
  IN VOID            *ResetData OPTIONAL
  )
{
  mLimit = LOG_MAX;
  Log ("ResetSystem type %d, status %r\n", ResetType, ResetStatus);
  mResetSystem (ResetType, ResetStatus, DataSize, ResetData);
}

STATIC
EFI_STATUS
EFIAPI
LogUpdateCapsule (
  IN EFI_CAPSULE_HEADER    **CapsuleHeaderArray,
  IN UINTN                 CapsuleCount,
  IN EFI_PHYSICAL_ADDRESS  ScatterGatherList OPTIONAL
  )
{
  EFI_STATUS  Status;

  Status = mUpdateCapsule (CapsuleHeaderArray, CapsuleCount, ScatterGatherList);
  Log ("UpdateCapsule (%d) -> %r\n", CapsuleCount, Status);
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
LogQueryCapsuleCapabilities (
  IN  EFI_CAPSULE_HEADER  **CapsuleHeaderArray,
  IN  UINTN               CapsuleCount,
  OUT UINT64              *MaximumCapsuleSize,
  OUT EFI_RESET_TYPE      *ResetType
  )
{
  EFI_STATUS  Status;

  Status = mQueryCapsuleCapabilities (CapsuleHeaderArray, CapsuleCount, MaximumCapsuleSize, ResetType);
  Log ("QueryCapsuleCapabilities -> %r\n", Status);
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
LogQueryVariableInfo (
  IN  UINT32  Attributes,
  OUT UINT64  *MaximumVariableStorageSize,
  OUT UINT64  *RemainingVariableStorageSize,
  OUT UINT64  *MaximumVariableSize
  )
{
  EFI_STATUS  Status;

  Status = mQueryVariableInfo (Attributes, MaximumVariableStorageSize, RemainingVariableStorageSize, MaximumVariableSize);
  Log ("QueryVariableInfo attr %x -> %r\n", Attributes, Status);
  return Status;
}

// Logged on the way in, before any driver's address change handler runs,
// and on the way out. It's called in physical mode, so the way-out line
// still goes to the area's physical address, which the handlers have
// changed to the OS's by then.
STATIC
EFI_STATUS
EFIAPI
LogSetVirtualAddressMap (
  IN UINTN                  MemoryMapSize,
  IN UINTN                  DescriptorSize,
  IN UINT32                 DescriptorVersion,
  IN EFI_MEMORY_DESCRIPTOR  *VirtualMap
  )
{
  EFI_STATUS             Status;
  EFI_MEMORY_DESCRIPTOR  *Desc;
  UINTN                  Index;
  volatile UINT8         *Physical;
  volatile UINT8         *Virtual;

  Log (
    "SetVirtualAddressMap: %d descriptors of %d bytes, version %d\n",
    (DescriptorSize != 0) ? MemoryMapSize / DescriptorSize : 0,
    DescriptorSize,
    DescriptorVersion
    );
  for (Index = 0; DescriptorSize != 0 && Index < MemoryMapSize / DescriptorSize; Index++) {
    Desc = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)VirtualMap + Index * DescriptorSize);
    Log (
      "  type %2d %lx-%lx -> %lx, attr %lx\n",
      Desc->Type,
      Desc->PhysicalStart,
      Desc->PhysicalStart + EFI_PAGES_TO_SIZE (Desc->NumberOfPages) - 1,
      Desc->VirtualStart,
      Desc->Attribute
      );
  }

  Physical = mPmsg;
  Status   = mSetVirtualAddressMap (MemoryMapSize, DescriptorSize, DescriptorVersion, VirtualMap);
  Virtual  = mPmsg;
  mPmsg    = Physical;
  Log ("SetVirtualAddressMap -> %r, log area now at %p\n", Status, Virtual);
  mPmsg    = Virtual;
  mVirtual = !EFI_ERROR (Status);

  // The loader is handing over to its kernel, which won't pet it
  if (!EFI_ERROR (Status) && mWatchdogKept) {
    Log ("watchdog left running (%d s from ExitBootServices)\n", S9_WATCHDOG_KEEP);
  } else if (!EFI_ERROR (Status) && mWatchdogArmed) {
    MmioWrite32 ((UINTN)mWdt + WDT_EN, 0);
    mWatchdogArmed = FALSE;
    Log ("watchdog stopped (at %p)\n", mWdt);
  }

  return Status;
}

STATIC
VOID
LogCpuState (
  IN CONST CHAR8  *When
  )
{
  Log (
    "%a: EL%d, DAIF %lx, VBAR %lx, SCTLR %lx\n",
    When,
    (READ_SYSREG (CurrentEL) >> 2) & 3,
    READ_SYSREG (DAIF),
    READ_SYSREG (VBAR_EL1),
    READ_SYSREG (SCTLR_EL1)
    );
  Log (
    "  TTBR0 %lx, TTBR1 %lx, TCR %lx, MAIR %lx\n",
    READ_SYSREG (TTBR0_EL1),
    READ_SYSREG (TTBR1_EL1),
    READ_SYSREG (TCR_EL1),
    READ_SYSREG (MAIR_EL1)
    );
}

// An exception through UEFI's vectors after ExitBootServices: where and why,
// then a reset (nothing after this can go on)
STATIC
VOID
EFIAPI
LogException (
  IN     EFI_EXCEPTION_TYPE  ExceptionType,
  IN OUT EFI_SYSTEM_CONTEXT  SystemContext
  )
{
  EFI_SYSTEM_CONTEXT_AARCH64  *Context;

  Context = SystemContext.SystemContextAArch64;
  mLimit  = LOG_MAX;
  if (ExceptionType == EXCEPT_AARCH64_IRQ) {
    // Acknowledge it, to see which (ICC_IAR1_EL1)
    Log ("IRQ: INTID %d\n", (UINT32)READ_SYSREG (S3_0_C12_C12_0) & 0xFFFFFF);
  }

  Log (
    "exception %d: ELR %lx, ESR %lx (class %x), FAR %lx, SPSR %lx\n",
    ExceptionType,
    Context->ELR,
    Context->ESR,
    (UINT32)(Context->ESR >> 26) & 0x3F,
    Context->FAR,
    Context->SPSR
    );
  Log ("  LR %lx, SP %lx, X0 %lx, X1 %lx\n", Context->LR, Context->SP, Context->X0, Context->X1);
  LogCpuState ("  at the exception");
  Log ("resetting\n");

  {
    register UINT64  X0 __asm__ ("x0") = PSCI_SYSTEM_RESET;

    __asm__ volatile ("smc #0" : "+r" (X0) : : "x1", "x2", "x3", "memory");
  }

  for ( ; ;) {
  }
}

// Called while boot services still work: UEFI's own exception handlers
// print to the screen, which a loader may no longer show
STATIC
VOID
CatchExceptions (
  VOID
  )
{
  STATIC CONST EFI_EXCEPTION_TYPE  Types[] = {
    EXCEPT_AARCH64_SYNCHRONOUS_EXCEPTIONS,
    EXCEPT_AARCH64_FIQ,
    EXCEPT_AARCH64_SERROR
  };
  EFI_CPU_ARCH_PROTOCOL  *Cpu;
  EFI_STATUS             Status;
  UINTN                  Index;

  Status = gBS->LocateProtocol (&gEfiCpuArchProtocolGuid, NULL, (VOID **)&Cpu);
  mCpu   = EFI_ERROR (Status) ? NULL : Cpu;
  for (Index = 0; !EFI_ERROR (Status) && Index < ARRAY_SIZE (Types); Index++) {
    // Replace whatever handler is there
    Cpu->RegisterInterruptHandler (Cpu, Types[Index], NULL);
    Status = Cpu->RegisterInterruptHandler (Cpu, Types[Index], LogException);
  }

  Log ("exception handlers -> %r\n", Status);
}

// Clear the area and start logging (once: a loader may call
// ExitBootServices again when its memory map key is stale)
STATIC
VOID
StartLog (
  VOID
  )
{
  if (mStarted) {
    return;
  }

  ZeroMem ((VOID *)mPmsg, SIZE_1KB + 2 * LOG_MAX);
  WriteBackDataCacheRange ((VOID *)mPmsg, SIZE_1KB + 2 * LOG_MAX);
  mLen     = 0;
  mStarted = TRUE;
}

// Another driver's DEBUG error or ASSERT before ExitBootServices, with the
// driver's GUID (registered at TPL_HIGH_LEVEL, so called as it's reported)
STATIC
EFI_STATUS
EFIAPI
LogBootError (
  IN EFI_STATUS_CODE_TYPE   Type,
  IN EFI_STATUS_CODE_VALUE  Value,
  IN UINT32                 Instance,
  IN EFI_GUID               *CallerId,
  IN EFI_STATUS_CODE_DATA   *Data
  )
{
  EFI_DEBUG_INFO  *Debug;
  CHAR8           Line[160];
  UINTN           Len;
  UINTN           Index;
  UINT8           *Bytes;

  if (Data == NULL) {
    return EFI_SUCCESS;
  }

  Len = AsciiSPrint (Line, sizeof (Line), "%8ld [%g] ", Now (), CallerId);
  if (CompareGuid (&Data->Type, &gEfiStatusCodeDataTypeDebugGuid)) {
    // EFI_DEBUG_INFO, 12 UINT64 arguments, then the format
    Debug = (EFI_DEBUG_INFO *)(Data + 1);
    if ((Debug->ErrorLevel & DEBUG_ERROR) == 0) {
      return EFI_SUCCESS;
    }

    Len += AsciiBSPrint (
             Line + Len,
             sizeof (Line) - Len,
             (CHAR8 *)((UINT64 *)(Debug + 1) + 12),
             (BASE_LIST)(Debug + 1)
             );
  } else if ((Type & EFI_STATUS_CODE_TYPE_MASK) == EFI_ERROR_CODE) {
    // An ASSERT's data: line number, then the file and the expression
    Bytes = (UINT8 *)(Data + 1);
    Len  += AsciiSPrint (Line + Len, sizeof (Line) - Len, "status %08x %08x, line %d: ", Type, Value, *(UINT32 *)Bytes);
    for (Index = 4; Index < Data->Size && Len < sizeof (Line) - 2; Index++) {
      if ((Bytes[Index] >= 0x20) && (Bytes[Index] < 0x7F)) {
        Line[Len++] = Bytes[Index];
      } else if ((Len > 0) && (Line[Len - 1] != ' ')) {
        Line[Len++] = ' ';
      }
    }

    Line[Len++] = '\n';
    Line[Len]   = '\0';
  } else {
    return EFI_SUCCESS;
  }

  Append (Line, Len);
  return EFI_SUCCESS;
}

#if S9_MARK_RVA != 0
// MARK='s marker (see the top of this file)
STATIC UINT32  mMarker[] = {
  0xD5382004,   // mrs  x4, ttbr0_el1
  0xD5381006,   // mrs  x6, sctlr_el1
  0xD538C007,   // mrs  x7, vbar_el1
  0xD508780F,   // at   s1e1r, x15
  0xD5033FDF,   // isb
  0xD5387405,   // mrs  x5, par_el1
  0xD280FF08,   // mov  x8, #0x7f8
  0xF2B42788,   // movk x8, #0xa13c, lsl #16
  0xD5087808,   // at   s1e1r, x8
  0xD5033FDF,   // isb
  0xD5387409,   // mrs  x9, par_el1
  0xD2888000,   // mov  x0, #0x4400
  0xF2BFF760,   // movk x0, #0xffbb, lsl #16
  0xD518A200,   // msr  mair_el1, x0
  0xD286A300,   // mov  x0, #0x3518
  0xF2B01000,   // movk x0, #0x8080, lsl #16
  0xF2C00040,   // movk x0, #0x2, lsl #32
  0xD5182040,   // msr  tcr_el1, x0
  0xD29E0000,   // mov  x0, #0xf000
  0xF2B52240,   // movk x0, #0xa912, lsl #16
  0xD5182000,   // msr  ttbr0_el1, x0
  0xD5033FDF,   // isb
  0xD508871F,   // tlbi vmalle1
  0xD5033F9F,   // dsb  sy
  0xD5033FDF,   // isb
  0xD280FF01,   // mov  x1, #0x7f8
  0xF2B42781,   // movk x1, #0xa13c, lsl #16
  0xD28A6422,   // mov  x2, #0x5321
  0xF2A9A722,   // movk x2, #0x4d39, lsl #16
  0xF2CA4822,   // movk x2, #0x5241, lsl #32
  0xF2E14962,   // movk x2, #0xa4b, lsl #48
  0xF9000022,   // str  x2, [x1]
  0xF9020022,   // str  x2, [x1, #0x400]
  0xF901F824,   // str  x4, [x1, #0x3f0]
  0xF901F42F,   // str  x15, [x1, #0x3e8]
  0xF901F025,   // str  x5, [x1, #0x3e0]
  0xF901EC26,   // str  x6, [x1, #0x3d8]
  0xF901FC29,   // str  x9, [x1, #0x3f8]
  0xF901E827,   // str  x7, [x1, #0x3d0]
  0xD50B7E21,   // dc   civac, x1
  0x91100023,   // add  x3, x1, #0x400
  0xD50B7E23,   // dc   civac, x3
  0xD5033F9F,   // dsb  sy
  0xD2800120,   // mov  x0, #0x9
  0xF2B08000,   // movk x0, #0x8400, lsl #16
  0xD4000003,   // smc  #0
  0x14000000    // b    .
};
#endif

// MARK=: the marker over winload's code, found from where its
// ExitBootServices call returns
STATIC
VOID
PlaceMarker (
  IN UINT8  *Return
  )
{
 #if S9_MARK_RVA != 0
  EFI_MEMORY_ATTRIBUTE_PROTOCOL  *Attributes;
  EFI_PHYSICAL_ADDRESS           Page;
  UINT8                          *Target;
  EFI_STATUS                     Status;

  if (*(UINT32 *)Return != WINLOAD_EBS_RETURN_CODE) {
    Log ("marker: %08x at the return address, not this winload's; no marker\n", *(UINT32 *)Return);
    return;
  }

  Target = Return - WINLOAD_EBS_RETURN_RVA + S9_MARK_RVA;
  Page   = (UINTN)Target & ~(UINTN)(EFI_PAGE_SIZE - 1);
  Status = gBS->LocateProtocol (&gEfiMemoryAttributeProtocolGuid, NULL, (VOID **)&Attributes);
  if (!EFI_ERROR (Status)) {
    Status = Attributes->ClearMemoryAttributes (Attributes, Page, 2 * EFI_PAGE_SIZE, EFI_MEMORY_RO);
  }

  CopyMem (Target, mMarker, sizeof (mMarker));
  WriteBackInvalidateDataCacheRange (Target, sizeof (mMarker));
  InvalidateInstructionCacheRange (Target, sizeof (mMarker));
  Log ("marker at winload RVA %x (%p, writable: %r): %08x\n", S9_MARK_RVA, Target, Status, *(UINT32 *)Target);
 #endif
}

// Start the watchdog's count from zero; it bites (bark and bite at the same
// count, and no bark interrupt) after WATCHDOG_SECONDS, or S9_WATCHDOG_KEEP
// seconds if the counter holds that
STATIC
VOID
ArmWatchdog (
  VOID
  )
{
  UINT32  Seconds = WATCHDOG_SECONDS;

  MmioWrite32 (WDT_BASE + WDT_EN, 0);
  MmioWrite32 (WDT_BASE + WDT_RST, 1);
 #if S9_WATCHDOG_KEEP != 0
  MmioWrite32 (WDT_BASE + WDT_BITE_TIME, S9_WATCHDOG_KEEP * WDT_HZ);
  if (MmioRead32 (WDT_BASE + WDT_BITE_TIME) == S9_WATCHDOG_KEEP * WDT_HZ) {
    Seconds       = S9_WATCHDOG_KEEP;
    mWatchdogKept = TRUE;
  } else {
    Log (
      "watchdog can't count %d s (BITE reads %x after %x)\n",
      S9_WATCHDOG_KEEP,
      MmioRead32 (WDT_BASE + WDT_BITE_TIME),
      S9_WATCHDOG_KEEP * WDT_HZ
      );
  }

 #endif
  MmioWrite32 (WDT_BASE + WDT_BARK_TIME, Seconds * WDT_HZ);
  MmioWrite32 (WDT_BASE + WDT_BITE_TIME, Seconds * WDT_HZ);
  MmioWrite32 (WDT_BASE + WDT_EN, 1);
  mWatchdogArmed = TRUE;
  Log (
    "watchdog armed, %d s: EN %x, STS %x, BITE %x\n",
    Seconds,
    MmioRead32 (WDT_BASE + WDT_EN),
    MmioRead32 (WDT_BASE + WDT_STS),
    MmioRead32 (WDT_BASE + WDT_BITE_TIME)
    );
}

// How the firmware describes its runtime memory to an OS: the memory map's
// runtime entries and the Memory Attributes Table, which an OS like Windows
// maps them by (RO and XP per region), and where SetVirtualAddressMap is
STATIC
VOID
LogRuntimeMemory (
  VOID
  )
{
  STATIC UINT8                 Map[SIZE_16KB];
  EFI_MEMORY_DESCRIPTOR        *Desc;
  EFI_MEMORY_ATTRIBUTES_TABLE  *Mat;
  UINTN                        MapSize;
  UINTN                        MapKey;
  UINTN                        DescSize;
  UINT32                       DescVersion;
  UINTN                        Index;

  Log ("SetVirtualAddressMap at %p\n", gRT->SetVirtualAddressMap);
  MapSize = sizeof (Map);
  if (!EFI_ERROR (gBS->GetMemoryMap (&MapSize, (EFI_MEMORY_DESCRIPTOR *)Map, &MapKey, &DescSize, &DescVersion))) {
    for (Index = 0; Index < MapSize / DescSize; Index++) {
      Desc = (EFI_MEMORY_DESCRIPTOR *)(Map + Index * DescSize);
      if ((Desc->Attribute & EFI_MEMORY_RUNTIME) != 0) {
        Log ("  map: type %d, %lx, %lx pages, attr %lx\n", Desc->Type, Desc->PhysicalStart, Desc->NumberOfPages, Desc->Attribute);
      }
    }
  }

  Mat = NULL;
  for (Index = 0; Index < gST->NumberOfTableEntries; Index++) {
    if (CompareGuid (&gST->ConfigurationTable[Index].VendorGuid, &gEfiMemoryAttributesTableGuid)) {
      Mat = gST->ConfigurationTable[Index].VendorTable;
    }
  }

  if (Mat == NULL) {
    Log ("  no Memory Attributes Table\n");
    return;
  }

  Log ("  MAT: version %d, %d entries, flags %x\n", Mat->Version, Mat->NumberOfEntries, Mat->Flags);
  for (Index = 0; Index < Mat->NumberOfEntries; Index++) {
    Desc = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)(Mat + 1) + Index * Mat->DescriptorSize);
    Log ("  MAT: type %d, %lx, %lx pages, attr %lx\n", Desc->Type, Desc->PhysicalStart, Desc->NumberOfPages, Desc->Attribute);
  }
}

// What could still interrupt a loader: the CPU's pending interrupts (ISR_EL1
// I, F and A bits), the generic timers, and every interrupt the GIC has
// enabled (and of those, pending)
STATIC
VOID
LogInterrupts (
  IN CONST CHAR8  *When
  )
{
  UINTN   Index;
  UINT32  Enabled;
  UINT32  Pending;

  Log (
    "%a: ISR %lx, CNTP_CTL %lx, CNTV_CTL %lx, DAIF %lx\n",
    When,
    READ_SYSREG (ISR_EL1),
    READ_SYSREG (CNTP_CTL_EL0),
    READ_SYSREG (CNTV_CTL_EL0),
    READ_SYSREG (DAIF)
    );
  Enabled = MmioRead32 (GICR_SGI_BASE + GIC_ISENABLER);
  Pending = MmioRead32 (GICR_SGI_BASE + GIC_ISPENDR);
  if (Enabled != 0) {
    Log ("  GICR SGI/PPI enabled %x, pending %x\n", Enabled, Pending & Enabled);
  }

  for (Index = 1; Index < 32; Index++) {
    Enabled = MmioRead32 (GICD_BASE + GIC_ISENABLER + 4 * Index);
    Pending = MmioRead32 (GICD_BASE + GIC_ISPENDR + 4 * Index);
    if (Enabled != 0) {
      Log ("  GICD SPI %d-%d enabled %x, pending %x\n", 32 * Index, 32 * Index + 31, Enabled, Pending & Enabled);
    }
  }
}

// ExitBootServices itself, so the log shows whether it returns to the loader
// (the event handlers, this driver's among them, run inside it)
STATIC
EFI_STATUS
EFIAPI
LogExitBootServices (
  IN EFI_HANDLE  ImageHandle,
  IN UINTN       MapKey
  )
{
  EFI_STATUS                 Status;
  EFI_LOADED_IMAGE_PROTOCOL  *Image;
  BOOLEAN                    Linux;

  StartLog ();
  Log ("ExitBootServices called, map key %lx, from %p\n", MapKey, RETURN_ADDRESS (0));
  Linux = FALSE;
  if (!EFI_ERROR (gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Image))) {
    Log ("  by the image at %p-%lx\n", Image->ImageBase, (UINT64)(UINTN)Image->ImageBase + Image->ImageSize - 1);
    Linux = (Image->ImageSize > 0x3C) && (*(UINT32 *)((UINT8 *)Image->ImageBase + 0x38) == LINUX_ARM64_MAGIC);
  }

  if (!Linux) {
    ArmWatchdog ();
    PlaceMarker (RETURN_ADDRESS (0));
  }

  CatchExceptions ();
  LogCpuState ("before");
  if (!Linux) {
    LogInterrupts ("before");
    LogRuntimeMemory ();
  }

  Status = mExitBootServices (ImageHandle, MapKey);
  Log ("ExitBootServices -> %r\n", Status);

  // A loader that isn't Linux (which masks interrupts straight away) gets
  // RtLogDxe's handler for IRQs too: one after ExitBootServices is logged,
  // and the phone resets
  if (!EFI_ERROR (Status) && !Linux) {
    LogInterrupts ("after");
    if (mCpu != NULL) {
      mCpu->RegisterInterruptHandler (mCpu, EXCEPT_AARCH64_IRQ, NULL);
      Log ("IRQ handler -> %r\n", mCpu->RegisterInterruptHandler (mCpu, EXCEPT_AARCH64_IRQ, LogException));
    }
  }

  return Status;
}

// Put the logging versions of the runtime services and ExitBootServices in
// place at ReadyToBoot, before any OS loader runs and could keep copies of
// the originals. They log nothing until ExitBootServices.
STATIC
VOID
WrapRuntimeServices (
  VOID
  )
{
  if (mGetTime != NULL) {
    return;
  }

  mGetTime                   = gRT->GetTime;
  mSetTime                   = gRT->SetTime;
  mGetWakeupTime             = gRT->GetWakeupTime;
  mSetWakeupTime             = gRT->SetWakeupTime;
  mGetVariable               = gRT->GetVariable;
  mGetNextVariableName       = gRT->GetNextVariableName;
  mSetVariable               = gRT->SetVariable;
  mGetNextHighMonotonicCount = gRT->GetNextHighMonotonicCount;
  mResetSystem               = gRT->ResetSystem;
  mUpdateCapsule             = gRT->UpdateCapsule;
  mQueryCapsuleCapabilities  = gRT->QueryCapsuleCapabilities;
  mQueryVariableInfo         = gRT->QueryVariableInfo;
  mSetVirtualAddressMap      = gRT->SetVirtualAddressMap;

  gRT->GetTime                   = LogGetTime;
  gRT->SetTime                   = LogSetTime;
  gRT->GetWakeupTime             = LogGetWakeupTime;
  gRT->SetWakeupTime             = LogSetWakeupTime;
  gRT->GetVariable               = LogGetVariable;
  gRT->GetNextVariableName       = LogGetNextVariableName;
  gRT->SetVariable               = LogSetVariable;
  gRT->GetNextHighMonotonicCount = LogGetNextHighMonotonicCount;
  gRT->ResetSystem               = LogResetSystem;
  gRT->UpdateCapsule             = LogUpdateCapsule;
  gRT->QueryCapsuleCapabilities  = LogQueryCapsuleCapabilities;
  gRT->QueryVariableInfo         = LogQueryVariableInfo;
  gRT->SetVirtualAddressMap      = LogSetVirtualAddressMap;

  gRT->Hdr.CRC32 = 0;
  gBS->CalculateCrc32 (gRT, gRT->Hdr.HeaderSize, &gRT->Hdr.CRC32);

  mExitBootServices     = gBS->ExitBootServices;
  gBS->ExitBootServices = LogExitBootServices;
  gBS->Hdr.CRC32        = 0;
  gBS->CalculateCrc32 (gBS, gBS->Hdr.HeaderSize, &gBS->Hdr.CRC32);
}

STATIC
VOID
EFIAPI
OnReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  WrapRuntimeServices ();
  gBS->CloseEvent (Event);
}

// ExitBootServices' event: logged in case a loader got here without the
// wrapper (ExitBootServices before ReadyToBoot)
STATIC
VOID
EFIAPI
OnExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  StartLog ();
  Log ("RtLogDxe: ExitBootServices event\n");
  if (mRsc != NULL) {
    mRsc->Unregister (LogBootError);
    mRsc = NULL;
  }
}

// SetVirtualAddressMap: still called in physical mode, so log first, then
// move this driver's pointers to the OS's virtual addresses (RuntimeDxe
// converts the table's own)
STATIC
VOID
EFIAPI
OnVirtualAddressChange (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  Log ("RtLogDxe: address change event\n");

  EfiConvertPointer (0, (VOID **)&mPmsg);
  EfiConvertPointer (0, (VOID **)&mWdt);
  EfiConvertPointer (0, (VOID **)&mGetTime);
  EfiConvertPointer (0, (VOID **)&mSetTime);
  EfiConvertPointer (0, (VOID **)&mGetWakeupTime);
  EfiConvertPointer (0, (VOID **)&mSetWakeupTime);
  EfiConvertPointer (0, (VOID **)&mGetVariable);
  EfiConvertPointer (0, (VOID **)&mGetNextVariableName);
  EfiConvertPointer (0, (VOID **)&mSetVariable);
  EfiConvertPointer (0, (VOID **)&mGetNextHighMonotonicCount);
  EfiConvertPointer (0, (VOID **)&mResetSystem);
  EfiConvertPointer (0, (VOID **)&mUpdateCapsule);
  EfiConvertPointer (0, (VOID **)&mQueryCapsuleCapabilities);
  EfiConvertPointer (0, (VOID **)&mQueryVariableInfo);
}

EFI_STATUS
EFIAPI
RtLogDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_GCD_MEMORY_SPACE_DESCRIPTOR  Desc;
  EFI_STATUS                       Status;

  // Runtime memory, so the OS maps it for runtime calls, and write-back
  // cached (Append cleans what it writes to RAM). MemoryMapLib makes it
  // runtime data already; reserved memory needs the runtime attribute, though
  // Windows' loader doesn't map reserved memory even then
  Status = gDS->GetMemorySpaceDescriptor (PMSG_BASE, &Desc);
  if (!EFI_ERROR (Status) && (Desc.GcdMemoryType == EfiGcdMemoryTypeReserved)) {
    Status = gDS->SetMemorySpaceCapabilities (PMSG_BASE, PMSG_SIZE, Desc.Capabilities | EFI_MEMORY_WB | EFI_MEMORY_RUNTIME);
    if (!EFI_ERROR (Status)) {
      Status = gDS->SetMemorySpaceAttributes (PMSG_BASE, PMSG_SIZE, EFI_MEMORY_WB | EFI_MEMORY_RUNTIME);
    }
  }

  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "RtLogDxe: can't make %lx a runtime region: %r\n", PMSG_BASE, Status));
    return Status;
  }

  // The watchdog's page too (MMIO), for SetVirtualAddressMap to stop it
  Status = gDS->GetMemorySpaceDescriptor (WDT_BASE, &Desc);
  if (!EFI_ERROR (Status)) {
    Status = gDS->SetMemorySpaceCapabilities (WDT_BASE, SIZE_4KB, Desc.Capabilities | EFI_MEMORY_UC | EFI_MEMORY_RUNTIME);
  }

  if (!EFI_ERROR (Status)) {
    Status = gDS->SetMemorySpaceAttributes (WDT_BASE, SIZE_4KB, EFI_MEMORY_UC | EFI_MEMORY_RUNTIME);
  }

  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "RtLogDxe: can't make the watchdog's page runtime MMIO: %r\n", Status));
  }

  Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_NOTIFY, OnExitBootServices, NULL, &gEfiEventExitBootServicesGuid, &mExitBootServicesEvent);
  if (!EFI_ERROR (Status)) {
    Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_NOTIFY, OnVirtualAddressChange, NULL, &gEfiEventVirtualAddressChangeGuid, &mVirtualAddressChangeEvent);
  }

  if (!EFI_ERROR (Status)) {
    Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, OnReadyToBoot, NULL, &gEfiEventReadyToBootGuid, &mReadyToBootEvent);
  }

  if (!EFI_ERROR (Status)) {
    StartLog ();
    Log ("RtLogDxe: boot errors from here\n");
    if (!EFI_ERROR (gBS->LocateProtocol (&gEfiRscHandlerProtocolGuid, NULL, (VOID **)&mRsc))) {
      Log ("RtLogDxe: status code hook -> %r\n", mRsc->Register (LogBootError, TPL_HIGH_LEVEL));
    } else {
      mRsc = NULL;
      Log ("RtLogDxe: no status code router\n");
    }
  }

  DEBUG ((DEBUG_INFO, "RtLogDxe: logging to %lx after ExitBootServices: %r\n", PMSG_BASE, Status));
  return Status;
}
