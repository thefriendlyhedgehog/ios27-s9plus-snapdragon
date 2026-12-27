/** @file
  CpuPerfDxe: the CPU clusters and the L3 at a working speed for an OS that
  doesn't set them itself.

  On the SDM845 the CPUs' and the L3's clocks and voltages belong to the
  OSM (Operating State Manager), one block per clock domain, which runs
  from a lookup table the boot firmware fills: an OS picks a row by writing
  its index to the block's perf state register, and the OSM moves the PLL
  and the voltage itself. Linux does that in qcom-cpufreq-hw (the clusters)
  and osm-l3 (the L3), which both work on the S9+. Windows does it through
  Qualcomm's PEP, which the card's Windows doesn't have: it keeps what the
  firmware left, and draws everything on the CPU (Microsoft's basic display
  and render drivers).

  So at ReadyToBoot and again at ExitBootServices this driver logs each
  block's table and current row and picks the fastest row at or below
  this driver's cap for it (CPUPERF_*_KHZ). Its exit handler runs after the
  Qualcomm drivers' (it is in the APRIORI list, ahead of them, and the DXE
  core signals a group's newest event first), so nothing of theirs moves
  the clocks back. Linux's own drivers take over from whatever is set.

  The gold cluster's cap is below its top speed: nothing in Windows watches
  the temperature here (the PEP's thermal side, Linux's LMh driver), and
  the OSM only follows the row it is given.

  Registers as Linux's drivers use them (drivers/cpufreq/qcom-cpufreq-hw.c,
  drivers/interconnect/qcom/osm-l3.c, sdm845.dtsi). It also logs what
  Qualcomm's ClockDxe says about each cluster (its CPU perf level calls),
  and sets a cluster through ClockDxe when the cluster's OSM block reads as
  not enabled (the gold cluster is powered down in UEFI). The messages are
  DEBUG errors sent as status codes (the DSC gives this driver that
  DebugLib), so RtLogDxe's log has them.

  The first boots set the silver cluster (Windows measured 1766 MHz on
  CPUs 0-3) but not the gold one (826 MHz, its lowest row, on CPUs 4-7):
  in UEFI only CPU 0 runs, and the gold cluster is powered down. So before
  setting it, this driver turns CPU 4 on through PSCI (CPU_ON, with a stub
  that spins on a flag with the MMU off), sets the gold block while the
  cluster is up, then lets CPU 4 turn itself off (CPU_OFF) and waits until
  PSCI says it is off, so Windows can start it as usual.
**/

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Library/ArmSmcLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>

// PSCI (SMC64), and CPU 4's affinity (Lineage's DT: cpu@400)
#define PSCI_CPU_ON         0xC4000003
#define PSCI_AFFINITY_INFO  0xC4000004
#define AFFINITY_ON         0
#define AFFINITY_OFF        1
#define GOLD_CPU            0x400

// CPU 4's stub, entered with the MMU and caches off and x0 = the flag's
// address: wait for the flag, then PSCI CPU_OFF
STATIC CONST UINT32  mGoldStub[] = {
  0xB9400001,   // 1: ldr  w1, [x0]
  0x34FFFFE1,   //    cbz  w1, 1b
  0xD2800040,   //    mov  x0, #0x2
  0xF2B08000,   //    movk x0, #0x8400, lsl #16   (CPU_OFF, 0x84000002)
  0xD4000003,   //    smc  #0
  0x14000000,   //    b    .
};
#define GOLD_FLAG_OFFSET  0x100

// The OSM blocks (Lineage's DT: osm_l3_base, osm_pwrcl_base, osm_perfcl_base)
#define OSM_ENABLE      0x000
#define OSM_FREQ_LUT    0x110
#define OSM_VOLT_LUT    0x114
#define OSM_LUT_ROW     32
#define OSM_LUT_ROWS    40
#define OSM_PERF_STATE  0x920

#define LUT_SRC(v)    (((v) >> 30) & 0x3)
#define LUT_L_VAL(v)  ((v) & 0xFF)
#define XO_KHZ        19200
// Rows with source 0 run from GPLL0 divided by 2
#define GPLL0_DIV_KHZ  300000

// Caps, kHz: silver at its top (1766.4 MHz), gold at about 2 GHz of its
// 2803.2, the L3 at its top
#define CPUPERF_SILVER_KHZ  1766400
#define CPUPERF_GOLD_KHZ    1996800
#define CPUPERF_L3_KHZ      1478400

typedef struct {
  CONST CHAR8    *Name;
  UINTN          Base;
  UINT32         CapKhz;
  UINT32         Row;       // the row picked at ReadyToBoot
  BOOLEAN        Valid;
} OSM_DOMAIN;

STATIC OSM_DOMAIN  mDomains[] = {
  { "silver", 0x17D43000, CPUPERF_SILVER_KHZ },
  { "gold",   0x17D45800, CPUPERF_GOLD_KHZ   },
  { "L3",     0x17D41000, CPUPERF_L3_KHZ     },
};

// Qualcomm's ClockDxe protocol (QcomPkg's EFIClock.h), up to the CPU perf
// level calls, which need version 0x10006
#define CLOCK_PROTOCOL_GUID \
  { 0x241AFAE6, 0x885F, 0x4F6C, { 0xA7, 0xEA, 0xC2, 0x8E, 0xAB, 0x79, 0xC3, 0xE5 } }
#define CLOCK_PERF_VERSION  0x10006

typedef struct _CLOCK_PROTOCOL CLOCK_PROTOCOL;

typedef EFI_STATUS (EFIAPI *CLOCK_PERF_LEVEL)(CLOCK_PROTOCOL *This, UINT32 Cpu, UINT32 *Level);
typedef EFI_STATUS (EFIAPI *CLOCK_PERF_FREQ)(CLOCK_PROTOCOL *This, UINT32 Cpu, UINT32 Level, UINT32 *Hz, UINT32 *Mv);
typedef EFI_STATUS (EFIAPI *CLOCK_SET_PERF)(CLOCK_PROTOCOL *This, UINT32 Cpu, UINT32 Level, UINT32 *Hz);

struct _CLOCK_PROTOCOL {
  UINT64              Version;
  VOID                *Other[16];   // GetClockID ... ResetClock
  CLOCK_PERF_LEVEL    GetMaxPerfLevel;
  CLOCK_PERF_LEVEL    GetMinPerfLevel;
  CLOCK_PERF_FREQ     GetCpuPerfLevelFrequency;
  CLOCK_SET_PERF      SetCpuPerfLevel;
  CLOCK_PERF_LEVEL    GetCpuPerfLevel;
};

STATIC EFI_GUID   mClockGuid = CLOCK_PROTOCOL_GUID;
STATIC EFI_EVENT  mReadyToBootEvent;
STATIC EFI_EVENT  mExitBootServicesEvent;

STATIC
UINT32
RowKhz (
  IN UINTN   Base,
  IN UINT32  Row
  )
{
  UINT32  Data;

  Data = MmioRead32 (Base + OSM_FREQ_LUT + Row * OSM_LUT_ROW);
  return LUT_SRC (Data) ? LUT_L_VAL (Data) * XO_KHZ : GPLL0_DIV_KHZ;
}

/**
  Logs a block's table (once) and its current row, and picks the fastest
  row at or below its cap. The table ends where a row repeats the one
  before it, as qcom-cpufreq-hw reads it.
**/
STATIC
VOID
ReadDomain (
  IN OUT OSM_DOMAIN  *Domain
  )
{
  UINT32  Row;
  UINT32  Khz;
  UINT32  Prev;
  UINT32  Current;

  Current = MmioRead32 (Domain->Base + OSM_PERF_STATE);
  DEBUG ((
    DEBUG_ERROR,
    "CpuPerfDxe: %a: OSM enable %x, perf state %x, row 0 %x\n",
    Domain->Name,
    MmioRead32 (Domain->Base + OSM_ENABLE),
    Current,
    MmioRead32 (Domain->Base + OSM_FREQ_LUT)
    ));
  if ((MmioRead32 (Domain->Base + OSM_ENABLE) & BIT0) == 0) {
    return;
  }

  Prev    = 0;
  for (Row = 0; Row < OSM_LUT_ROWS; Row++) {
    Khz = RowKhz (Domain->Base, Row);
    if ((Row > 0) && (Khz == Prev)) {
      break;
    }

    DEBUG ((
      DEBUG_ERROR,
      "CpuPerfDxe: %a row %d: %d kHz, %d mV%a\n",
      Domain->Name,
      Row,
      Khz,
      MmioRead32 (Domain->Base + OSM_VOLT_LUT + Row * OSM_LUT_ROW) & 0xFFF,
      (Row == Current) ? " (current)" : ""
      ));
    if (Khz <= Domain->CapKhz) {
      Domain->Row   = Row;
      Domain->Valid = TRUE;
    }

    Prev = Khz;
  }
}

STATIC
VOID
SetDomain (
  IN OSM_DOMAIN   *Domain,
  IN CONST CHAR8  *When
  )
{
  UINT32  Before;

  if (!Domain->Valid) {
    return;
  }

  Before = MmioRead32 (Domain->Base + OSM_PERF_STATE);
  MmioWrite32 (Domain->Base + OSM_PERF_STATE, Domain->Row);
  DEBUG ((
    DEBUG_ERROR,
    "CpuPerfDxe: %a: %a: row %d (%d kHz) -> row %d (%d kHz)\n",
    When,
    Domain->Name,
    Before,
    (Before < OSM_LUT_ROWS) ? RowKhz (Domain->Base, Before) : 0,
    MmioRead32 (Domain->Base + OSM_PERF_STATE),
    RowKhz (Domain->Base, Domain->Row)
    ));
}

/**
  Logs ClockDxe's view of a cluster (0 silver, 1 gold, 2 tried too) and,
  when the OSM block couldn't be used directly, sets the fastest level at
  or below the cap through ClockDxe.
**/
STATIC
VOID
ClockCluster (
  IN CLOCK_PROTOCOL  *Clock,
  IN UINT32          Cluster,
  IN OSM_DOMAIN      *Domain   OPTIONAL
  )
{
  EFI_STATUS  Status;
  UINT32      Min;
  UINT32      Max;
  UINT32      Cur;
  UINT32      Level;
  UINT32      Hz;
  UINT32      Mv;
  UINT32      Pick;

  Status = Clock->GetMinPerfLevel (Clock, Cluster, &Min);
  if (!EFI_ERROR (Status)) {
    Status = Clock->GetMaxPerfLevel (Clock, Cluster, &Max);
  }

  if (!EFI_ERROR (Status)) {
    Status = Clock->GetCpuPerfLevel (Clock, Cluster, &Cur);
  }

  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "CpuPerfDxe: ClockDxe cluster %d: %r\n", Cluster, Status));
    return;
  }

  Pick = Min;
  for (Level = Min; Level <= Max; Level++) {
    Hz = 0;
    Mv = 0;
    Status = Clock->GetCpuPerfLevelFrequency (Clock, Cluster, Level, &Hz, &Mv);
    DEBUG ((
      DEBUG_ERROR,
      "CpuPerfDxe: ClockDxe cluster %d level %d: %d kHz, %d mV, %r%a\n",
      Cluster,
      Level,
      Hz / 1000,
      Mv,
      Status,
      (Level == Cur) ? " (current)" : ""
      ));
    if (!EFI_ERROR (Status) && (Domain != NULL) && (Hz / 1000 <= Domain->CapKhz)) {
      Pick = Level;
    }
  }

  if ((Domain != NULL) && !Domain->Valid) {
    Hz     = 0;
    Status = Clock->SetCpuPerfLevel (Clock, Cluster, Pick, &Hz);
    Clock->GetCpuPerfLevel (Clock, Cluster, &Cur);
    DEBUG ((
      DEBUG_ERROR,
      "CpuPerfDxe: ClockDxe cluster %d: set level %d -> %r, %d kHz, now level %d; OSM perf state %x\n",
      Cluster,
      Pick,
      Status,
      Hz / 1000,
      Cur,
      MmioRead32 (Domain->Base + OSM_PERF_STATE)
      ));
  }
}

STATIC
UINTN
Psci (
  IN UINTN  Function,
  IN UINTN  Arg1,
  IN UINTN  Arg2,
  IN UINTN  Arg3
  )
{
  ARM_SMC_ARGS  Args;

  ZeroMem (&Args, sizeof (Args));
  Args.Arg0 = Function;
  Args.Arg1 = Arg1;
  Args.Arg2 = Arg2;
  Args.Arg3 = Arg3;
  ArmCallSmc (&Args);
  return Args.Arg0;
}

/**
  Waits up to Ms milliseconds for CPU 4 to reach State; returns the last
  AFFINITY_INFO answer.
**/
STATIC
UINTN
WaitGold (
  IN UINTN  State,
  IN UINTN  Ms
  )
{
  UINTN  Info;

  for ( ; ; ) {
    Info = Psci (PSCI_AFFINITY_INFO, GOLD_CPU, 0, 0);
    if ((Info == State) || (Ms-- == 0)) {
      return Info;
    }

    gBS->Stall (1000);
  }
}

/**
  The gold block, read and set with CPU 4 on (see the top).
**/
STATIC
VOID
SetGoldAwake (
  IN OSM_DOMAIN  *Gold
  )
{
  EFI_STATUS            Status;
  EFI_PHYSICAL_ADDRESS  Page;
  volatile UINT32       *Flag;
  UINTN                 Ret;
  UINTN                 Info;

  Page   = BASE_4GB - 1;
  Status = gBS->AllocatePages (AllocateMaxAddress, EfiBootServicesCode, 1, &Page);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "CpuPerfDxe: gold: no page for the stub: %r\n", Status));
    return;
  }

  CopyMem ((VOID *)(UINTN)Page, mGoldStub, sizeof (mGoldStub));
  Flag  = (volatile UINT32 *)(UINTN)(Page + GOLD_FLAG_OFFSET);
  *Flag = 0;
  WriteBackDataCacheRange ((VOID *)(UINTN)Page, EFI_PAGE_SIZE);
  InvalidateInstructionCacheRange ((VOID *)(UINTN)Page, EFI_PAGE_SIZE);

  Ret  = Psci (PSCI_CPU_ON, GOLD_CPU, (UINTN)Page, (UINTN)Flag);
  Info = WaitGold (AFFINITY_ON, 50);
  DEBUG ((DEBUG_ERROR, "CpuPerfDxe: gold: CPU_ON %lx, affinity info %lx\n", Ret, Info));
  if (Ret == 0) {
    ReadDomain (Gold);
    SetDomain (Gold, "CPU 4 on");
  }

  *Flag = 1;
  WriteBackDataCacheRange ((VOID *)Flag, sizeof (*Flag));
  Info = WaitGold (AFFINITY_OFF, 100);
  DEBUG ((
    DEBUG_ERROR,
    "CpuPerfDxe: gold: CPU 4 released, affinity info %lx; OSM enable %x, perf state %x\n",
    Info,
    MmioRead32 (Gold->Base + OSM_ENABLE),
    MmioRead32 (Gold->Base + OSM_PERF_STATE)
    ));
  if (Info != AFFINITY_OFF) {
    // Leave the page alone: CPU 4 may still run from it
    return;
  }

  gBS->FreePages (Page, 1);
}

STATIC
VOID
EFIAPI
OnReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  UINTN           i;
  CLOCK_PROTOCOL  *Clock;

  gBS->CloseEvent (Event);
  for (i = 0; i < ARRAY_SIZE (mDomains); i++) {
    ReadDomain (&mDomains[i]);
    SetDomain (&mDomains[i], "ReadyToBoot");
  }

  SetGoldAwake (&mDomains[1]);

  if (EFI_ERROR (gBS->LocateProtocol (&mClockGuid, NULL, (VOID **)&Clock))) {
    DEBUG ((DEBUG_ERROR, "CpuPerfDxe: no ClockDxe protocol\n"));
    return;
  }

  DEBUG ((DEBUG_ERROR, "CpuPerfDxe: ClockDxe version %lx\n", Clock->Version));
  if (Clock->Version < CLOCK_PERF_VERSION) {
    return;
  }

  ClockCluster (Clock, 0, &mDomains[0]);
  ClockCluster (Clock, 1, &mDomains[1]);
  ClockCluster (Clock, 2, NULL);
}

STATIC
VOID
EFIAPI
OnExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  UINTN  i;

  for (i = 0; i < ARRAY_SIZE (mDomains); i++) {
    if (mDomains[i].Valid) {
      SetDomain (&mDomains[i], "ExitBootServices");
    } else {
      DEBUG ((
        DEBUG_ERROR,
        "CpuPerfDxe: ExitBootServices: %a: OSM enable %x, perf state %x\n",
        mDomains[i].Name,
        MmioRead32 (mDomains[i].Base + OSM_ENABLE),
        MmioRead32 (mDomains[i].Base + OSM_PERF_STATE)
        ));
    }
  }
}

EFI_STATUS
EFIAPI
CpuPerfDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  OnReadyToBoot,
                  NULL,
                  &gEfiEventReadyToBootGuid,
                  &mReadyToBootEvent
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return gBS->CreateEventEx (
                EVT_NOTIFY_SIGNAL,
                TPL_CALLBACK,
                OnExitBootServices,
                NULL,
                &gEfiEventExitBootServicesGuid,
                &mExitBootServicesEvent
                );
}
