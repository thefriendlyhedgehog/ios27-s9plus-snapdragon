/** @file
  HypProbe: after ExitBootServices, what an OS kernel does with the CPU at
  EL1, one step at a time, to find what stops Windows' loader on this phone.

  Windows' winload calls ExitBootServices, gets Success, and never calls the
  firmware again (windows-s9plus/README.md). Linux, which boots, keeps
  UEFI's page tables and registers for a while; Windows sets up its kernel
  half (TTBR1_EL1 and TCR_EL1), its own MAIR_EL1, SCTLR_EL1 and exception
  vectors. Samsung's hypervisor (uH, with RKP) runs at EL2, where it can
  trap and check an EL1 OS's writes to these registers.

  Each step is logged before and after it runs, through RtLogDxe: a
  GetVariable call with HYP_PROBE_GUID, which RtLogDxe writes to Lineage's
  pmsg area as the variable's name alone. After the step that installs the
  probe's own vectors, a synchronous exception (an EL2 trap sent back as an
  undefined instruction, say) is logged and stepped over, so later steps
  still run; anything else resets the phone through PSCI. A step whose
  "after" line never appears hung in it. At the end the phone resets
  through PSCI, and U-Boot's marker brings Lineage back.
**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

// RtLogDxe logs a GetVariable call with this GUID as a line of text
#define HYP_PROBE_GUID \
  { 0x3c5e8a41, 0x7b2d, 0x4f96, { 0xa1, 0x0e, 0x5d, 0x93, 0xc2, 0x47, 0xb8, 0x16 } }

#define PSCI_VERSION                 0x84000000
#define PSCI_FEATURES                0x8400000A
#define PSCI_SYSTEM_RESET            0x84000009
#define PSCI_CPU_SUSPEND_64          0xC4000001
#define PSCI_SYSTEM_RESET2_64        0xC4000012
#define PSCI_MEM_PROTECT             0x84000013
#define PSCI_MEM_PROTECT_RANGE_64    0xC4000014
#define SMCCC_VERSION                0x80000000
#define SMCCC_ARCH_FEATURES          0x80000001
#define SMCCC_ARCH_WORKAROUND_1      0x80008000
#define SMCCC_ARCH_WORKAROUND_2      0x80007FFF

// The bottom of the TTBR1 half with T1SZ = 16 (48-bit kernel addresses)
#define KERNEL_VA  0xFFFF000000000000ULL

// Page table entries (4 KiB granule): a table, and a page of normal
// write-back memory (MAIR index 3 in UEFI's MAIR) that nothing may execute
#define PT_TABLE        0x3ULL
#define PT_PAGE         (0x3ULL | BIT10 | (3ULL << 8) | (3ULL << 2) | BIT53 | BIT54)

// TCR_EL1 fields for the TTBR1 half: T1SZ, IRGN1/ORGN1 write-back,
// SH1 inner shareable, TG1 4 KiB, and EPD1 (walks off when set)
#define TCR_T1SZ_MASK   (0x3FULL << 16)
#define TCR_EPD1        BIT23
#define TCR_TTBR1_48    ((16ULL << 16) | (1ULL << 24) | (1ULL << 26) | (3ULL << 28) | (2ULL << 30))
#define TCR_TTBR1_MASK  (TCR_T1SZ_MASK | (3ULL << 24) | (3ULL << 26) | (3ULL << 28) | (3ULL << 30))

// What a Windows-like kernel adds to SCTLR_EL1 (SA0, DZE, UCT, nTWI,
// nTWE, UCI), all about EL0
#define SCTLR_EL0_BITS  (BIT4 | BIT14 | BIT15 | BIT16 | BIT18 | BIT26)

#define READ_SYSREG(Name)  ({ UINT64 _V; __asm__ volatile ("mrs %0, " #Name : "=r" (_V)); _V; })
#define WRITE_SYSREG(Name, Value) \
  __asm__ volatile ("msr " #Name ", %0; isb" : : "r" ((UINT64)(Value)) : "memory")

STATIC EFI_GUID  mProbeGuid = HYP_PROBE_GUID;

// Written by the vectors below: count, ESR, FAR and ELR of the last
// synchronous exception
volatile UINT64  gHypProbeTrap[4];
STATIC UINT64    mTrapsSeen;

extern UINT8  HypProbeVectors[];

// The probe's vectors (2 KiB aligned, 16 entries of 128 bytes). A
// synchronous exception from EL1 is counted and stepped over; anything else
// resets the phone.
__asm__ (
  "  .text\n"
  "  .balign 2048\n"
  "  .globl HypProbeVectors\n"
  "HypProbeVectors:\n"
  "  .rept 4\n"
  "  b HypProbeOther\n"
  "  .balign 128\n"
  "  .endr\n"
  "  b HypProbeSync\n"
  "  .balign 128\n"
  "  .rept 11\n"
  "  b HypProbeOther\n"
  "  .balign 128\n"
  "  .endr\n"
  "HypProbeSync:\n"
  "  stp x0, x1, [sp, #-16]!\n"
  "  adrp x1, gHypProbeTrap\n"
  "  add x1, x1, :lo12:gHypProbeTrap\n"
  "  ldr x0, [x1]\n"
  "  add x0, x0, #1\n"
  "  str x0, [x1]\n"
  "  mrs x0, esr_el1\n"
  "  str x0, [x1, #8]\n"
  "  mrs x0, far_el1\n"
  "  str x0, [x1, #16]\n"
  "  mrs x0, elr_el1\n"
  "  str x0, [x1, #24]\n"
  "  add x0, x0, #4\n"
  "  msr elr_el1, x0\n"
  "  ldp x0, x1, [sp], #16\n"
  "  eret\n"
  "HypProbeOther:\n"
  "  movz x0, #0x0009\n"
  "  movk x0, #0x8400, lsl #16\n"
  "  smc #0\n"
  "  b .\n"
  );

// One line to Lineage's pmsg area, through RtLogDxe
STATIC
VOID
Log (
  IN CONST CHAR8  *Format,
  ...
  )
{
  VA_LIST  Args;
  CHAR8    Line[96];
  CHAR16   Name[96];
  UINTN    Index;
  UINTN    DataSize;

  VA_START (Args, Format);
  AsciiVSPrint (Line, sizeof (Line), Format, Args);
  VA_END (Args);
  for (Index = 0; Line[Index] != 0; Index++) {
    Name[Index] = Line[Index];
  }

  Name[Index] = 0;
  DataSize    = 0;
  gRT->GetVariable (Name, &mProbeGuid, NULL, &DataSize, NULL);
}

// A trap the vectors stepped over since the last check
STATIC
VOID
CheckTrap (
  VOID
  )
{
  if (gHypProbeTrap[0] == mTrapsSeen) {
    return;
  }

  mTrapsSeen = gHypProbeTrap[0];
  Log (
    "  trapped: ESR %lx (class %x), FAR %lx, at %lx",
    gHypProbeTrap[1],
    (UINT32)(gHypProbeTrap[1] >> 26) & 0x3F,
    gHypProbeTrap[2],
    gHypProbeTrap[3]
    );
}

STATIC
UINT64
Smc (
  IN UINT64  Function,
  IN UINT64  Arg
  )
{
  register UINT64  X0 __asm__ ("x0") = Function;
  register UINT64  X1 __asm__ ("x1") = Arg;

  __asm__ volatile ("smc #0" : "+r" (X0), "+r" (X1) : : "x2", "x3", "memory");
  return X0;
}

STATIC
UINT64
Hvc (
  IN UINT64  Function,
  IN UINT64  Arg
  )
{
  register UINT64  X0 __asm__ ("x0") = Function;
  register UINT64  X1 __asm__ ("x1") = Arg;

  __asm__ volatile ("hvc #0" : "+r" (X0), "+r" (X1) : : "x2", "x3", "memory");
  return X0;
}

STATIC
VOID
PsciSystemReset (
  VOID
  )
{
  Smc (PSCI_SYSTEM_RESET, 0);
  for ( ; ;) {
  }
}

EFI_STATUS
EFIAPI
HypProbeMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_PHYSICAL_ADDRESS  Pages;
  UINT64                *Table[4];
  UINT64                *Buffer;
  UINT64                Value;
  UINT64                Tcr;
  UINTN                 MapSize;
  UINTN                 MapKey;
  UINTN                 DescSize;
  UINT32                DescVersion;
  VOID                  *Map;
  UINTN                 Try;
  UINTN                 Index;
  EFI_STATUS            Status;

  // Four page tables (levels 0 to 3) mapping one page at KERNEL_VA: the
  // fifth, which holds a known value
  Status = gBS->AllocatePages (AllocateAnyPages, EfiLoaderData, 5, &Pages);
  if (EFI_ERROR (Status)) {
    Print (L"HypProbe: out of memory\n");
    return Status;
  }

  ZeroMem ((VOID *)(UINTN)Pages, 5 * EFI_PAGE_SIZE);
  for (Index = 0; Index < 4; Index++) {
    Table[Index] = (UINT64 *)(UINTN)(Pages + Index * EFI_PAGE_SIZE);
  }

  Buffer     = (UINT64 *)(UINTN)(Pages + 4 * EFI_PAGE_SIZE);
  Buffer[0]  = 0x5339485950524F42ULL;   // "BORPYH9S"
  Table[0][0] = (UINT64)(UINTN)Table[1] | PT_TABLE;
  Table[1][0] = (UINT64)(UINTN)Table[2] | PT_TABLE;
  Table[2][0] = (UINT64)(UINTN)Table[3] | PT_TABLE;
  Table[3][0] = (UINT64)(UINTN)Buffer | PT_PAGE;
  WriteBackDataCacheRange ((VOID *)(UINTN)Pages, 5 * EFI_PAGE_SIZE);

  Print (L"HypProbe: ExitBootServices, then EL1 register steps; the phone resets at the end\n");

  MapSize = 0;
  gBS->GetMemoryMap (&MapSize, NULL, &MapKey, &DescSize, &DescVersion);
  MapSize += 16 * DescSize;
  Map      = AllocatePool (MapSize);
  if (Map == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  for (Try = 0; Try < 4; Try++) {
    Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescSize, &DescVersion);
    if (!EFI_ERROR (Status)) {
      Status = gBS->ExitBootServices (ImageHandle, MapKey);
    }

    if (!EFI_ERROR (Status)) {
      break;
    }
  }

  if (EFI_ERROR (Status)) {
    PsciSystemReset ();
  }

  // As a kernel would, with nothing left to take interrupts
  __asm__ volatile ("msr daifset, #3" : : : "memory");

  Log ("probe: EL%d, MIDR %lx, MPIDR %lx", (READ_SYSREG (CurrentEL) >> 2) & 3, READ_SYSREG (MIDR_EL1), READ_SYSREG (MPIDR_EL1));
  Log ("  MMFR0 %lx, MMFR1 %lx, PFR0 %lx", READ_SYSREG (ID_AA64MMFR0_EL1), READ_SYSREG (ID_AA64MMFR1_EL1), READ_SYSREG (ID_AA64PFR0_EL1));
  Log ("  SCTLR %lx, TCR %lx, MAIR %lx", READ_SYSREG (SCTLR_EL1), READ_SYSREG (TCR_EL1), READ_SYSREG (MAIR_EL1));
  Log ("  CPACR %lx, CNTKCTL %lx", READ_SYSREG (CPACR_EL1), READ_SYSREG (CNTKCTL_EL1));

  // The firmware queries Windows' kernel makes (through SMC: the FADT
  // doesn't ask for HVC). MEM_PROTECT itself isn't called: it would have the
  // firmware wipe RAM, this log with it, at the reset.
  Log ("01 SMC queries");
  Log ("  PSCI_VERSION %lx", Smc (PSCI_VERSION, 0));
  Log ("  SMCCC_VERSION %lx", Smc (SMCCC_VERSION, 0));
  Log ("  FEATURES CPU_SUSPEND %lx", Smc (PSCI_FEATURES, PSCI_CPU_SUSPEND_64));
  Log ("  FEATURES SYSTEM_RESET2 %lx", Smc (PSCI_FEATURES, PSCI_SYSTEM_RESET2_64));
  Log ("  FEATURES MEM_PROTECT %lx", Smc (PSCI_FEATURES, PSCI_MEM_PROTECT));
  Log ("  FEATURES MEM_PROTECT_RANGE %lx", Smc (PSCI_FEATURES, PSCI_MEM_PROTECT_RANGE_64));
  Log ("  ARCH_FEATURES WORKAROUND_1 %lx", Smc (SMCCC_ARCH_FEATURES, SMCCC_ARCH_WORKAROUND_1));
  Log ("  ARCH_FEATURES WORKAROUND_2 %lx", Smc (SMCCC_ARCH_FEATURES, SMCCC_ARCH_WORKAROUND_2));

  // From here a trap is logged and stepped over instead of resetting
  if (((UINTN)HypProbeVectors & 0x7FF) != 0) {
    Log ("02 vectors at %p aren't 2 KiB aligned; resetting", HypProbeVectors);
    PsciSystemReset ();
  }

  Log ("02 VBAR_EL1 = %p", HypProbeVectors);
  WRITE_SYSREG (VBAR_EL1, (UINTN)HypProbeVectors);
  Log ("  VBAR now %lx", READ_SYSREG (VBAR_EL1));
  __asm__ volatile ("brk #0x5339");
  if (gHypProbeTrap[0] == 0) {
    Log ("  brk didn't reach the vectors");
  }

  mTrapsSeen = gHypProbeTrap[0];
  Log ("  brk -> ESR %lx (class %x)", gHypProbeTrap[1], (UINT32)(gHypProbeTrap[1] >> 26) & 0x3F);

  // Some Qualcomm hypervisors trap even reading ACTLR_EL1 (Mu's
  // HAS_ACTLR_EL1_UNIMPLEMENTED_ERRATA)
  Log ("03 read ACTLR_EL1");
  Value = READ_SYSREG (ACTLR_EL1);
  CheckTrap ();
  Log ("  ACTLR %lx", Value);

  Value = READ_SYSREG (MAIR_EL1);
  Log ("04 MAIR_EL1, same value");
  WRITE_SYSREG (MAIR_EL1, Value);
  CheckTrap ();
  Value = (Value & 0xFFFFFFFFULL) | (0xFF440C04ULL << 32);
  Log ("05 MAIR_EL1 = %lx", Value);
  WRITE_SYSREG (MAIR_EL1, Value);
  CheckTrap ();
  Log ("  MAIR now %lx", READ_SYSREG (MAIR_EL1));

  Value = READ_SYSREG (SCTLR_EL1);
  Log ("06 SCTLR_EL1, same value");
  WRITE_SYSREG (SCTLR_EL1, Value);
  CheckTrap ();
  Log ("07 SCTLR_EL1 = %lx", Value | SCTLR_EL0_BITS);
  WRITE_SYSREG (SCTLR_EL1, Value | SCTLR_EL0_BITS);
  CheckTrap ();
  Log ("  SCTLR now %lx", READ_SYSREG (SCTLR_EL1));

  Log ("08 CPACR, CNTKCTL, CONTEXTIDR, TPIDR, AMAIR");
  WRITE_SYSREG (CPACR_EL1, READ_SYSREG (CPACR_EL1));
  CheckTrap ();
  WRITE_SYSREG (CNTKCTL_EL1, READ_SYSREG (CNTKCTL_EL1) | BIT1);
  CheckTrap ();
  WRITE_SYSREG (CONTEXTIDR_EL1, 0x53);
  CheckTrap ();
  WRITE_SYSREG (TPIDR_EL1, 0x5339);
  CheckTrap ();
  WRITE_SYSREG (AMAIR_EL1, READ_SYSREG (AMAIR_EL1));
  CheckTrap ();
  Log ("  done");

  // The kernel half: TTBR1 first, with its walks still off (EPD1)
  Log ("09 TTBR1_EL1 = %p", Table[0]);
  WRITE_SYSREG (TTBR1_EL1, (UINTN)Table[0]);
  CheckTrap ();
  Log ("  TTBR1 now %lx", READ_SYSREG (TTBR1_EL1));

  Tcr = (READ_SYSREG (TCR_EL1) & ~(TCR_TTBR1_MASK | TCR_EPD1)) | TCR_TTBR1_48;
  Log ("10 TCR_EL1 = %lx (TTBR1 walks on)", Tcr);
  WRITE_SYSREG (TCR_EL1, Tcr);
  __asm__ volatile ("tlbi vmalle1; dsb nsh; isb" : : : "memory");
  CheckTrap ();
  Log ("  TCR now %lx", READ_SYSREG (TCR_EL1));

  Log ("11 read at %lx", KERNEL_VA);
  Value = *(volatile UINT64 *)(UINTN)KERNEL_VA;
  CheckTrap ();
  Log ("  read %lx, expected %lx", Value, Buffer[0]);

  // Last: an HVC goes to Samsung's hypervisor, which may never come back
  Log ("12 HVC PSCI_VERSION");
  Value = Hvc (PSCI_VERSION, 0);
  CheckTrap ();
  Log ("  HVC -> %lx", Value);

  Log ("13 SMC PSCI_VERSION %lx; resetting", Smc (PSCI_VERSION, 0));
  PsciSystemReset ();
  return EFI_SUCCESS;
}
