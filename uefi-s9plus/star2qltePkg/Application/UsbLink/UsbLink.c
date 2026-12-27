/** @file
  UsbLink: does the S9+'s USB-C port reach the Mac in device mode?

  Starts Qualcomm's USB function driver (UsbfnDwc3Dxe, the UEFI USB
  Function I/O protocol) as a plain vendor-specific device: pid.codes'
  test IDs (1209:0001), one interface with a bulk IN and a bulk OUT
  endpoint, which echoes what it receives. No storage, so the Mac has
  nothing to mount. Every USB event goes to \EFI\S9\USBLINK.TXT on the
  card's ESP (the volume it was started from), saved after every step;
  after 60 s it stops the controller and resets, so U-Boot's marker brings
  Lineage back. The APSS watchdog runs the whole time (30 s, petted in the
  event loop), so a crash or hang in the USB driver resets the phone too.

  On the S9+, VBUS goes to the MAX77705 (USB-C and charger), not to the
  PMIC Qualcomm's driver watches, so the controller never learns a cable is
  in (DetectPort says Not Ready). After configuring, UsbLink sets the VBUS
  override in the controller's QSCRATCH block the way Lineage's kernel does
  on a cable event (dwc3-msm.c's dwc3_override_vbus_status).

  The MAX77705 also switches D+/D- itself, and Samsung's MuicDxe opens that
  switch at boot (its MAX77705 init sets CONTROL1 to 0x3F). UsbLink sets it
  to USB through MuicDxe's own protocol first (Ghidra: the protocol's second
  function is the chip's SetPath, with the path in the first argument and
  no This; 1 is USB, CONTROL1 0x09).

  Qualcomm's drivers print their errors (and ASSERTs, which then hang) as
  status codes, which only reach the screen. UsbLink hooks the status code
  router and copies them into its log, saving it straight away, so a hang
  inside the USB driver leaves its last words on the card.

  It also wraps gBS->Stall while the event loop runs, logging each new
  caller (outside UsbLink) by address and by offset from the USB driver's
  EventHandler (0x3F08 in Ghidra), so a polling loop that never ends shows
  where it is.

  And for a hang that never stalls (a tight loop, or a register read that
  holds the bus), the watchdog barks 10 s before it bites: the bark's
  interrupt (SPI 0) records where the CPU was and returns into BarkRecovery,
  which saves the log and resets. No bark line means interrupts were masked
  or the bus was held.

  The bark does reach UEFI (a 1 s self-test at start), yet the driver's
  hang after its core soft reset raises none: so for the first EventHandler
  call UsbLink patches the driver's own MmioRead32 and MmioWrite32 (RVAs
  0xCF70 and 0xCFA8, checked by their first words) to jump into TraceRead
  and TraceWrite, which log and save each access before making it.

  The trace ends at the first Start Transfer command: the controller's
  first DMA (its TRB) stops the phone. So before the event loop UsbLink also
  logs the USB clocks' gates (GCC CBCRs, as Linux's gcc-sdm845.c lists them;
  bit 31 is CLK_OFF) and the apps SMMU's stream match for USB's SID 0x740
  (sdm845.dtsi): S2CR's type (0 translate, 1 bypass, 2 fault) and, for
  translation, the context bank's SCTLR, TTBR0 and fault status.

  There is none: no stream match group takes 0x740, and sCR0's USFCFG
  faults unmatched streams, so the controller's first DMA faults and the
  phone stops (Samsung's hypervisor seems to take the SMMU's global fault).
  HALIOMMU's attach of \_SB_.USB3-0 reports success but adds no match. So
  UsbLink adds one, in the first free group, SMR 0x740 mask 0. A bypass S2CR
  reads back as fault (Samsung's hypervisor, which owns the SMMU, allows no
  bypass), so like Linux it translates instead: the highest unused context
  bank, AArch64 stage 1 (the hypervisor adds its stage 2), one level of 1 GB
  blocks mapping the first 8 GB one to one, non-cacheable.

  That alone doesn't help. The SDM845's SMMU (qsmmu-v500) passes each
  master through a TBU, and USB's (anoc_2_tbu, stream IDs 0x400-0x7ff) sits
  in a power domain Linux votes on (hlos1_vote_aggre_noc_mmu_tbu2_gdsc, GCC
  0x17D038; the SD card's anoc_1_tbu is tbu1, 0x17D034). A collapsed TBU
  would hold the controller's first DMA, and the bus with it. So UsbLink
  votes it on (bit 0, SW_COLLAPSE, cleared) before the event loop. (Both
  TBUs read 80000001: on, though HLOS votes them off.)

  Nor that: so USB now shares the SD card's context bank and S2CR (SDC2,
  stream 0xA0, whose DMA works in UEFI), in case the XPUs reject the VMID
  of a context bank UsbLink sets up itself.

  Sharing SDC2's context bank works: events flow and the Mac resets the
  port, picks high speed and sends SET_ADDRESS. The driver writes DCFG's
  address itself and leaves the status stage to UsbLink. But the Mac gives
  a control request's status stage some 50 ms, so the event loop is now
  quiet: no screen output and no saves (the log is saved every 5 s), and the
  driver traces (TRACE_DRIVER) are off.

  With that, the Mac reads the device descriptor. For a control read the
  driver leaves the status stage to UsbLink too: once the data has gone, a
  zero-length receive on EP0 (else "No Pending CTRL Xfer").

  The Mac's side: watch for 1209:0001 in its USB tree while it runs.
**/

#include <Uefi.h>
#include <IndustryStandard/Usb.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Guid/StatusCodeDataTypeDebug.h>
#include <Guid/StatusCodeDataTypeId.h>
#include <Protocol/HardwareInterrupt.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/MemoryAttribute.h>
#include <Protocol/ReportStatusCodeHandler.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/UsbFunctionIo.h>

#define RUN_SECONDS  60
#define BULK_EP      1
#define BULK_SIZE    512
#define LOG_SIZE     SIZE_64KB

// The APSS watchdog (as RtLogDxe uses it): 32768 Hz, 20-bit counts
#define WDT_BASE       0x17980000
#define WDT_RST        0x04
#define WDT_EN         0x08
#define WDT_BARK_TIME  0x10
#define WDT_BITE_TIME  0x14
#define WDT_SECONDS    30
#define WDT_BARK_SECONDS  20
#define WDT_ENABLE     BIT0
#define WDT_BARK_IRQ   BIT1
#define WDT_BARK_INTID 32           // SPI 0

// Samsung's MuicDxe protocol (its FILE_GUID): Revision, then four functions;
// the second sets the MAX77705's D+/D- switch
#define MUIC_PROTOCOL_GUID \
  { 0x2CC73155, 0xA1F9, 0x4C4B, { 0x88, 0xE2, 0xCA, 0xF9, 0x39, 0x0E, 0x12, 0x6A } }
#define MUIC_PATH_OPEN  0
#define MUIC_PATH_USB   1

typedef EFI_STATUS (EFIAPI *MUIC_FUNCTION)(UINTN Arg);

typedef struct {
  UINT64           Revision;
  MUIC_FUNCTION    Get0;
  MUIC_FUNCTION    SetPath;
  MUIC_FUNCTION    Get2;
  MUIC_FUNCTION    Get3;
} MUIC_PROTOCOL;

STATIC EFI_GUID  mMuicGuid = MUIC_PROTOCOL_GUID;

// The primary USB controller (DWC3) and its Qualcomm wrapper's QSCRATCH
#define DWC3_BASE            0x0A600000
#define DWC3_DCTL            0xC704
#define DWC3_DSTS            0xC70C
#define QSCRATCH_BASE        0x0A6F8800
#define HS_PHY_CTRL          0x10
#define UTMI_OTG_VBUS_VALID  BIT20
#define SW_SESSVLD_SEL       BIT28
#define SS_PHY_CTRL          0x30
#define LANE0_PWR_PRESENT    BIT24

STATIC CHAR8               *mLog;
STATIC UINTN               mLogLen;
STATIC EFI_FILE_PROTOCOL   *mRoot;
STATIC UINTN               mMs;
STATIC BOOLEAN             mSaving;
STATIC EFI_STALL           mStall;
STATIC UINTN               mStallCaller;
STATIC UINTN               mStallCount;
STATIC UINTN               mStallLines;
STATIC UINTN               mSelfBase;
STATIC UINTN               mSelfSize;
STATIC UINTN               mUsbFnBase;
STATIC EFI_HARDWARE_INTERRUPT_PROTOCOL  *mGic;
STATIC EFI_SYSTEM_CONTEXT_AARCH64       mBark;
STATIC BOOLEAN                          mBarked;
STATIC BOOLEAN                          mBarkTest;

// UsbfnDwc3Dxe's EventHandler, in Ghidra's addresses (image base 0)
#define USBFN_EVENT_HANDLER_RVA  0x3F08
// ... and its IoLib's MmioRead32 and MmioWrite32, with their first words
#define USBFN_MMIO_READ_RVA      0xCF70
#define USBFN_MMIO_READ_WORD     0x92400408   // and x8, x0, #3
#define USBFN_MMIO_WRITE_RVA     0xCFA8
#define USBFN_MMIO_WRITE_WORD    0xAA0003E8   // mov x8, x0

STATIC BOOLEAN  mTrace;
STATIC BOOLEAN  mQuiet;
STATIC BOOLEAN  mStatusOut;     // a control read's data is on its way
STATIC UINT8    mStatusBuffer[64];

// Patch the driver's MMIO helpers and hook gBS->Stall (slow: each access is
// saved to the card before it's made)
#define TRACE_DRIVER  FALSE
STATIC UINTN    mTraceLines;
STATIC UINTN    mLastRead;
STATIC UINTN    mRepeats;
STATIC UINT32   mSavedRead[4];
STATIC UINT32   mSavedWrite[4];

#pragma pack(1)
typedef struct {
  EFI_USB_CONFIG_DESCRIPTOR       Config;
  EFI_USB_INTERFACE_DESCRIPTOR    Interface;
  EFI_USB_ENDPOINT_DESCRIPTOR     In;
  EFI_USB_ENDPOINT_DESCRIPTOR     Out;
} LINK_CONFIG;
#pragma pack()

STATIC EFI_USB_DEVICE_DESCRIPTOR  mDevice = {
  sizeof (EFI_USB_DEVICE_DESCRIPTOR), USB_DESC_TYPE_DEVICE,
  0x0200,                             // USB 2.0
  0, 0, 0,                            // class per interface
  64,                                 // EP0 packet size (the driver picks its own)
  0x1209, 0x0001,                     // pid.codes test VID/PID
  0x0100,
  0, 0, 0,                            // no strings
  1
};

STATIC LINK_CONFIG  mConfig = {
  { sizeof (EFI_USB_CONFIG_DESCRIPTOR), USB_DESC_TYPE_CONFIG, sizeof (LINK_CONFIG), 1, 1, 0, 0x80, 250 },
  { sizeof (EFI_USB_INTERFACE_DESCRIPTOR), USB_DESC_TYPE_INTERFACE, 0, 0, 2, 0xFF, 0, 0, 0 },
  { sizeof (EFI_USB_ENDPOINT_DESCRIPTOR), USB_DESC_TYPE_ENDPOINT, 0x80 | BULK_EP, USB_ENDPOINT_BULK, BULK_SIZE, 0 },
  { sizeof (EFI_USB_ENDPOINT_DESCRIPTOR), USB_DESC_TYPE_ENDPOINT, BULK_EP, USB_ENDPOINT_BULK, BULK_SIZE, 0 },
};

// String descriptor 0: the language IDs (US English)
STATIC UINT8  mLangIds[] = { 4, USB_DESC_TYPE_STRING, 0x09, 0x04 };

STATIC CONST CHAR8  *mMessages[] = {
  "None", "SetupPacket", "EndpointStatusChangedRx", "EndpointStatusChangedTx",
  "BusEventDetach", "BusEventAttach", "BusEventReset", "BusEventSuspend",
  "BusEventResume", "BusEventSpeed"
};

STATIC
VOID
ArmWatchdog (
  VOID
  )
{
  MmioWrite32 (WDT_BASE + WDT_EN, 0);
  MmioWrite32 (WDT_BASE + WDT_RST, 1);
  MmioWrite32 (WDT_BASE + WDT_BARK_TIME, WDT_BARK_SECONDS * 32768);
  MmioWrite32 (WDT_BASE + WDT_BITE_TIME, WDT_SECONDS * 32768);
  MmioWrite32 (WDT_BASE + WDT_EN, WDT_ENABLE | WDT_BARK_IRQ);
}

// Write the log so far to \EFI\S9\USBLINK.TXT, replacing what was there
STATIC
VOID
SaveLog (
  VOID
  )
{
  EFI_FILE_PROTOCOL  *File;
  UINTN              Size;

  if ((mRoot == NULL) || mSaving) {
    return;
  }

  mSaving = TRUE;
  if (!EFI_ERROR (mRoot->Open (mRoot, &File, L"\\EFI\\S9\\USBLINK.TXT", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0))) {
    File->Delete (File);
  }

  if (EFI_ERROR (mRoot->Open (mRoot, &File, L"\\EFI\\S9\\USBLINK.TXT", EFI_FILE_MODE_CREATE | EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0))) {
    mSaving = FALSE;
    return;
  }

  Size = mLogLen;
  File->Write (File, &Size, mLog);
  File->Flush (File);
  File->Close (File);
  mSaving = FALSE;
}

STATIC
VOID
LogRaw (
  IN CONST CHAR8  *Line,
  IN UINTN        Len
  )
{
  if (mLogLen + Len < LOG_SIZE) {
    CopyMem (mLog + mLogLen, Line, Len);
    mLogLen += Len;
  }
}

STATIC
VOID
Log (
  IN CONST CHAR8  *Format,
  ...
  );

// gBS->Stall while the event loop runs: logs each new caller outside
// UsbLink, then every 1000th call from the same one, and saves the log
STATIC
EFI_STATUS
EFIAPI
StallHook (
  IN UINTN  Microseconds
  )
{
  UINTN    Caller;
  EFI_TPL  Tpl;

  Caller = (UINTN)__builtin_return_address (0);
  if (!mSaving && (mStallLines < 300) && ((Caller < mSelfBase) || (Caller >= mSelfBase + mSelfSize))) {
    if (Caller != mStallCaller) {
      mStallCaller = Caller;
      mStallCount  = 0;
    }

    if ((mStallLines < 60) || (mStallCount % 1000 == 0)) {
      mStallLines++;
      Log (
        "  Stall %d us from %lx (UsbfnDwc3Dxe +%lx), call %d\n",
        Microseconds,
        Caller,
        Caller - mUsbFnBase,
        mStallCount + 1
        );
      Tpl = gBS->RaiseTPL (TPL_HIGH_LEVEL);
      gBS->RestoreTPL (Tpl);
      if (Tpl <= TPL_CALLBACK) {
        SaveLog ();
      }

      // A read that never completes stops here, after the save
      if (mStallLines <= 60) {
        Log (
          "    DCTL %08x DSTS %08x GSTS %08x DEPCMD0 %08x\n",
          MmioRead32 (DWC3_BASE + DWC3_DCTL),
          MmioRead32 (DWC3_BASE + DWC3_DSTS),
          MmioRead32 (DWC3_BASE + 0xC118),
          MmioRead32 (DWC3_BASE + 0xC80C)
          );
        if (Tpl <= TPL_CALLBACK) {
          SaveLog ();
        }
      }
    }

    mStallCount++;
  }

  return mStall (Microseconds);
}

STATIC
VOID
TraceSave (
  VOID
  )
{
  EFI_TPL  Tpl;

  MmioWrite32 (WDT_BASE + WDT_RST, 1);
  Tpl = gBS->RaiseTPL (TPL_HIGH_LEVEL);
  gBS->RestoreTPL (Tpl);
  if (Tpl <= TPL_CALLBACK) {
    SaveLog ();
  }
}

// The driver's MmioRead32, patched: a run of reads of one register is
// logged three times, then counted
STATIC
UINT32
EFIAPI
TraceRead (
  IN UINTN  Address
  )
{
  UINT32  Value;
  CHAR8   Line[24];

  if (!mTrace || mSaving || (mTraceLines >= 1500)) {
    return MmioRead32 (Address);
  }

  if (Address == mLastRead) {
    if (++mRepeats >= 3) {
      return MmioRead32 (Address);
    }
  } else {
    if (mRepeats >= 3) {
      Log ("    (read %d times)\n", mRepeats + 1);
    }

    mLastRead = Address;
    mRepeats  = 0;
  }

  mTraceLines++;
  Log ("    R %lx (%x)", Address, Address - DWC3_BASE);
  TraceSave ();
  Value = MmioRead32 (Address);
  LogRaw (Line, AsciiSPrint (Line, sizeof (Line), " = %08x\n", Value));
  return Value;
}

STATIC
UINT32
EFIAPI
TraceWrite (
  IN UINTN   Address,
  IN UINT32  Value
  )
{
  if (!mTrace || mSaving || (mTraceLines >= 1500)) {
    return MmioWrite32 (Address, Value);
  }

  if (mRepeats >= 3) {
    Log ("    (read %d times)\n", mRepeats + 1);
  }

  mLastRead = 0;
  mRepeats  = 0;
  mTraceLines++;
  Log ("    W %lx (%x) <- %08x\n", Address, Address - DWC3_BASE, Value);
  TraceSave ();
  return MmioWrite32 (Address, Value);
}

// ldr x16, #8; br x16; .quad Target (Address + 8 is 8-byte aligned)
STATIC
VOID
PatchJump (
  IN UINTN   Address,
  IN UINT32  *Saved,
  IN VOID    *Target
  )
{
  UINT32  *Code;

  Code = (UINT32 *)Address;
  CopyMem (Saved, Code, 16);
  Code[0]                = 0x58000050;
  Code[1]                = 0xD61F0200;
  *(UINT64 *)&Code[2]    = (UINT64)(UINTN)Target;
  WriteBackInvalidateDataCacheRange (Code, 16);
  InvalidateInstructionCacheRange (Code, 16);
}

STATIC
VOID
Unpatch (
  IN UINTN   Address,
  IN UINT32  *Saved
  )
{
  CopyMem ((VOID *)Address, Saved, 16);
  WriteBackInvalidateDataCacheRange ((VOID *)Address, 16);
  InvalidateInstructionCacheRange ((VOID *)Address, 16);
}

STATIC
VOID
LogBarkAddress (
  IN CONST CHAR8  *Name,
  IN UINT64       Address
  )
{
  if ((Address >= mUsbFnBase) && (Address < mUsbFnBase + SIZE_128KB)) {
    Log ("  %a %lx (UsbfnDwc3Dxe +%lx)\n", Name, Address, Address - mUsbFnBase);
  } else if ((Address >= mSelfBase) && (Address < mSelfBase + mSelfSize)) {
    Log ("  %a %lx (UsbLink +%lx)\n", Name, Address, Address - mSelfBase);
  } else {
    Log ("  %a %lx\n", Name, Address);
  }
}

// Where the bark interrupted: logged and saved here, back in thread context
STATIC
VOID
BarkRecovery (
  VOID
  )
{
  UINT32  *Code;

  Log ("watchdog bark: SPSR %lx, SP %lx\n", mBark.SPSR, mBark.SP);
  LogBarkAddress ("ELR", mBark.ELR);
  LogBarkAddress ("LR ", mBark.LR);
  Code = (UINT32 *)(UINTN)(mBark.ELR & ~3ULL);
  Log ("  code at ELR-8: %08x %08x [%08x] %08x\n", Code[-2], Code[-1], Code[0], Code[1]);
  Log (
    "  x0 %lx x1 %lx x2 %lx x3 %lx x8 %lx x9 %lx x19 %lx x20 %lx\n",
    mBark.X0,
    mBark.X1,
    mBark.X2,
    mBark.X3,
    mBark.X8,
    mBark.X9,
    mBark.X19,
    mBark.X20
    );
  SaveLog ();
  MmioWrite32 (WDT_BASE + WDT_EN, 0);
  gRT->ResetSystem (EfiResetWarm, EFI_SUCCESS, 0, NULL);
  CpuDeadLoop ();
}

// The watchdog's bark: note the interrupted context and return into
// BarkRecovery on the same stack, interrupts as they were
STATIC
VOID
EFIAPI
BarkHandler (
  IN HARDWARE_INTERRUPT_SOURCE  Source,
  IN EFI_SYSTEM_CONTEXT         SystemContext
  )
{
  MmioWrite32 (WDT_BASE + WDT_RST, 1);
  mGic->EndOfInterrupt (mGic, Source);
  if (mBarked) {
    return;
  }

  mBarked = TRUE;
  if (mBarkTest) {
    return;
  }

  CopyMem (&mBark, SystemContext.SystemContextAArch64, sizeof (mBark));
  SystemContext.SystemContextAArch64->ELR = (UINT64)(UINTN)BarkRecovery;
}

STATIC
VOID
Log (
  IN CONST CHAR8  *Format,
  ...
  )
{
  VA_LIST  Args;
  CHAR8    Line[256];
  UINTN    Len;

  Len = AsciiSPrint (Line, sizeof (Line), "%6d ", mMs);
  VA_START (Args, Format);
  Len += AsciiVSPrint (Line + Len, sizeof (Line) - Len, Format, Args);
  VA_END (Args);

  if (!mQuiet) {
    Print (L"%a", Line);
  }

  LogRaw (Line, Len);
}

// Another driver's DEBUG error or ASSERT, reported as a status code. Called
// at the reporter's TPL (registered at TPL_HIGH_LEVEL), so no Print; the log
// is saved here when the TPL allows it, since an ASSERT never returns.
STATIC
EFI_STATUS
EFIAPI
StatusCodeHook (
  IN EFI_STATUS_CODE_TYPE   Type,
  IN EFI_STATUS_CODE_VALUE  Value,
  IN UINT32                 Instance,
  IN EFI_GUID               *CallerId,
  IN EFI_STATUS_CODE_DATA   *Data
  )
{
  EFI_DEBUG_INFO  *Debug;
  CHAR8           Line[256];
  UINTN           Len;
  UINTN           Index;
  UINT8           *Bytes;
  EFI_TPL         Tpl;

  if (mSaving || (Data == NULL)) {
    return EFI_SUCCESS;
  }

  Len = AsciiSPrint (Line, sizeof (Line), "%6d [%g] ", mMs, CallerId);
  if (CompareGuid (&Data->Type, &gEfiStatusCodeDataTypeDebugGuid)) {
    // EFI_DEBUG_INFO, 12 UINT64 arguments, then the format
    Debug = (EFI_DEBUG_INFO *)(Data + 1);
    Len  += AsciiBSPrint (
              Line + Len,
              sizeof (Line) - Len,
              (CHAR8 *)((UINT64 *)(Debug + 1) + 12),
              (BASE_LIST)(Debug + 1)
              );
  } else {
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
  }

  LogRaw (Line, Len);

  // Only an ASSERT, which never returns, is worth the time a save takes
  if ((Type & EFI_STATUS_CODE_TYPE_MASK) == EFI_ERROR_CODE) {
    Tpl = gBS->RaiseTPL (TPL_HIGH_LEVEL);
    gBS->RestoreTPL (Tpl);
    if (Tpl <= TPL_CALLBACK) {
      SaveLog ();
    }
  }

  return EFI_SUCCESS;
}

// The USB clocks and the SMMU's view of USB, read before the first DMA
#define GCC_BASE   0x00100000
#define SMMU_BASE  0x15000000
#define USB_SID    0x740
#define SDC2_SID   0xA0
#define GCC_TBU1_GDSC  0x7D034    // hlos1_vote_aggre_noc_mmu_tbu1_gdsc
#define GCC_TBU2_GDSC  0x7D038    // hlos1_vote_aggre_noc_mmu_tbu2_gdsc

STATIC CONST struct {
  CONST CHAR8  *Name;
  UINT32       Offset;
} mUsbClocks[] = {
  { "usb30_prim_master",      0x0F00C },
  { "usb30_prim_sleep",       0x0F010 },
  { "usb30_prim_mock_utmi",   0x0F014 },
  { "usb3_prim_phy_aux",      0x0F04C },
  { "usb3_prim_phy_com_aux",  0x0F050 },
  { "cfg_noc_usb3_prim_axi",  0x0502C },
  { "aggre_usb3_prim_axi",    0x8201C },
  { "usb3_prim_clkref",       0x8C008 },
  { "usb_phy_cfg_ahb2phy",    0x6A004 },
};

STATIC
VOID
LogUsbBus (
  VOID
  )
{
  UINTN   Index;
  UINT32  Idr0;
  UINT32  Idr1;
  UINT32  Smr;
  UINT32  S2cr;
  UINT32  Id;
  UINT32  Mask;
  UINTN   PageSize;
  UINTN   CbBase;
  UINT32  Cb;
  UINTN   Free;
  BOOLEAN Matched;
  UINT64  *Table;
  UINTN   Bank;
  UINT32  SdS2cr;
  CHAR8   Line[24];

  for (Index = 0; Index < ARRAY_SIZE (mUsbClocks); Index++) {
    Log ("  gcc %a: %08x\n", mUsbClocks[Index].Name, MmioRead32 (GCC_BASE + mUsbClocks[Index].Offset));
  }

  // The TBUs' power votes: bit 0 set is a vote to collapse
  Log (
    "  TBU votes: tbu1 (SD) %08x, tbu2 (USB) %08x\n",
    MmioRead32 (GCC_BASE + GCC_TBU1_GDSC),
    MmioRead32 (GCC_BASE + GCC_TBU2_GDSC)
    );
  if ((MmioRead32 (GCC_BASE + GCC_TBU2_GDSC) & BIT0) != 0) {
    MmioAnd32 (GCC_BASE + GCC_TBU2_GDSC, ~(UINT32)BIT0);
    gBS->Stall (1000);
    Log ("  tbu2 voted on: %08x\n", MmioRead32 (GCC_BASE + GCC_TBU2_GDSC));
  }

  SaveLog ();
  Log ("  SMMU: reading\n");
  SaveLog ();
  Idr0 = MmioRead32 (SMMU_BASE + 0x20);
  Idr1 = MmioRead32 (SMMU_BASE + 0x24);
  Log ("  SMMU sCR0 %08x IDR0 %08x IDR1 %08x sGFSR %08x\n", MmioRead32 (SMMU_BASE), Idr0, Idr1, MmioRead32 (SMMU_BASE + 0x48));
  SaveLog ();
  PageSize = (Idr1 & BIT31) ? SIZE_64KB : SIZE_4KB;
  CbBase   = SMMU_BASE + (UINTN)(1 << (((Idr1 >> 28) & 7) + 1)) * PageSize;
  Matched = FALSE;
  for (Index = 0; Index < (Idr0 & 0xFF); Index++) {
    Smr = MmioRead32 (SMMU_BASE + 0x800 + 4 * Index);
    Id   = Smr & 0x7FFF;
    Mask = (Smr >> 16) & 0x7FFF;
    if (((Smr & BIT31) == 0) || (((Id ^ USB_SID) & ~Mask & 0x7FFF) != 0)) {
      continue;
    }

    Matched = TRUE;
    S2cr    = MmioRead32 (SMMU_BASE + 0xC00 + 4 * Index);
    Cb      = S2cr & 0xFF;
    Log ("  SMR %d: %08x (id %x mask %x), S2CR %08x (type %d, CB %d)\n", Index, Smr, Id, Mask, S2cr, (S2cr >> 16) & 3, Cb);
    if (((S2cr >> 16) & 3) == 0) {
      Log (
        "    CBAR %08x; CB SCTLR %08x TTBR0 %lx TCR %08x FSR %08x FAR %lx\n",
        MmioRead32 (SMMU_BASE + PageSize + 4 * Cb),
        MmioRead32 (CbBase + Cb * PageSize),
        MmioRead64 (CbBase + Cb * PageSize + 0x20),
        MmioRead32 (CbBase + Cb * PageSize + 0x30),
        MmioRead32 (CbBase + Cb * PageSize + 0x58),
        MmioRead64 (CbBase + Cb * PageSize + 0x60)
        );
    }
  }

  Log ("  SMMU: %d stream match groups read; valid:", Idr0 & 0xFF);
  SdS2cr = MAX_UINT32;
  Free = MAX_UINTN;
  for (Index = 0; Index < (Idr0 & 0xFF); Index++) {
    Smr = MmioRead32 (SMMU_BASE + 0x800 + 4 * Index);
    if ((Smr & BIT31) != 0) {
      LogRaw (Line, AsciiSPrint (Line, sizeof (Line), " %d:%x/%x", Index, Smr & 0x7FFF, (Smr >> 16) & 0x7FFF));
      if (((Smr & 0x7FFF) ^ SDC2_SID) & ~((Smr >> 16) & 0x7FFF) & 0x7FFF) {
      } else {
        SdS2cr = MmioRead32 (SMMU_BASE + 0xC00 + 4 * Index);
      }
    } else if (Free == MAX_UINTN) {
      Free = Index;
    }
  }

  LogRaw ("\n", 1);
  for (Index = 0; Index < (Idr0 & 0xFF); Index++) {
    Smr = MmioRead32 (SMMU_BASE + 0x800 + 4 * Index);
    if ((Smr & BIT31) == 0) {
      continue;
    }

    S2cr = MmioRead32 (SMMU_BASE + 0xC00 + 4 * Index);
    Cb   = S2cr & 0xFF;
    Log (
      "    group %d sid %x: S2CR %08x; CB %d CBAR %08x CBA2R %08x SCTLR %08x TTBR0 %lx\n",
      Index,
      Smr & 0x7FFF,
      S2cr,
      Cb,
      MmioRead32 (SMMU_BASE + PageSize + 4 * Cb),
      MmioRead32 (SMMU_BASE + PageSize + 0x800 + 4 * Cb),
      MmioRead32 (CbBase + Cb * PageSize),
      MmioRead64 (CbBase + Cb * PageSize + 0x20)
      );
  }

  SaveLog ();
  if (!Matched && (Free != MAX_UINTN) && (SdS2cr != MAX_UINT32)) {
    MmioWrite32 (SMMU_BASE + 0xC00 + 4 * Free, SdS2cr);
    MmioWrite32 (SMMU_BASE + 0x800 + 4 * Free, BIT31 | USB_SID);
    MemoryFence ();
    Log (
      "  SMMU: group %d for USB, SD's S2CR: SMR %08x S2CR %08x\n",
      Free,
      MmioRead32 (SMMU_BASE + 0x800 + 4 * Free),
      MmioRead32 (SMMU_BASE + 0xC00 + 4 * Free)
      );
    return;
  }

  if (Matched || (Free == MAX_UINTN)) {
    Log ("  SMMU: %a\n", Matched ? "USB already matched" : "no free group");
    return;
  }

  // The highest context bank no valid group uses, and not enabled
  for (Cb = (Idr1 & 0xFF); Cb-- > 0;) {
    for (Index = 0; Index < (Idr0 & 0xFF); Index++) {
      if (((MmioRead32 (SMMU_BASE + 0x800 + 4 * Index) & BIT31) != 0) &&
          ((MmioRead32 (SMMU_BASE + 0xC00 + 4 * Index) & 0xFF) == Cb))
      {
        break;
      }
    }

    if ((Index == (Idr0 & 0xFF)) && ((MmioRead32 (CbBase + Cb * PageSize) & BIT0) == 0)) {
      break;
    }
  }

  Table = AllocateAlignedPages (1, EFI_PAGE_SIZE);
  if ((Table == NULL) || (Cb >= (Idr1 & 0xFF))) {
    Log ("  SMMU: no table or no free context bank\n");
    return;
  }

  // 1 GB blocks: AF, AP read/write at any level, attribute 0, valid
  ZeroMem (Table, EFI_PAGE_SIZE);
  for (Index = 0; Index < 8; Index++) {
    Table[Index] = LShiftU64 (Index, 30) | BIT10 | BIT6 | BIT0;
  }

  WriteBackDataCacheRange (Table, EFI_PAGE_SIZE);

  Bank = CbBase + Cb * PageSize;
  MmioWrite32 (Bank, 0);                                         // SCTLR off
  MmioWrite32 (SMMU_BASE + PageSize + 0x800 + 4 * Cb, BIT0);     // CBA2R: AArch64
  MmioWrite32 (SMMU_BASE + PageSize + 4 * Cb, (1 << 16) | (0xF << 12) | (3 << 8)); // CBAR: S1, S2 bypass
  MmioWrite32 (Bank + 0x10, 2);                                  // TCR2: 40-bit PA
  MmioWrite32 (Bank + 0x30, 25 | BIT23);                         // TCR: 39-bit VA, 4 KB, no TTBR1 walks
  MmioWrite32 (Bank + 0x38, 0x44);                               // MAIR0: normal non-cacheable
  MmioWrite64 (Bank + 0x20, (UINT64)(UINTN)Table);               // TTBR0, ASID 0
  MmioWrite32 (Bank + 0x618, 0);                                 // TLBIALL
  MmioWrite32 (Bank + 0x5C, MmioRead32 (Bank + 0x58));           // clear FSR
  MmioWrite32 (Bank, BIT0 | BIT1 | BIT2 | BIT5 | BIT6);          // SCTLR: M, TRE, AFE, CFRE, CFIE
  MmioWrite32 (SMMU_BASE + 0xC00 + 4 * Free, Cb);                // S2CR: translate in Cb
  MmioWrite32 (SMMU_BASE + 0x800 + 4 * Free, BIT31 | USB_SID);   // SMR: 0x740, mask 0
  MemoryFence ();
  Log (
    "  SMMU: group %d -> CB %d: SMR %08x S2CR %08x CBAR %08x CBA2R %08x\n",
    Free,
    Cb,
    MmioRead32 (SMMU_BASE + 0x800 + 4 * Free),
    MmioRead32 (SMMU_BASE + 0xC00 + 4 * Free),
    MmioRead32 (SMMU_BASE + PageSize + 4 * Cb),
    MmioRead32 (SMMU_BASE + PageSize + 0x800 + 4 * Cb)
    );
  Log (
    "    SCTLR %08x TCR %08x TCR2 %08x MAIR0 %08x TTBR0 %lx (table %p) FSR %08x\n",
    MmioRead32 (Bank),
    MmioRead32 (Bank + 0x30),
    MmioRead32 (Bank + 0x10),
    MmioRead32 (Bank + 0x38),
    MmioRead64 (Bank + 0x20),
    Table,
    MmioRead32 (Bank + 0x58)
    );
}

STATIC
VOID
LogController (
  IN CONST CHAR8  *When
  )
{
  UINT32  Dsts;

  Dsts = MmioRead32 (DWC3_BASE + DWC3_DSTS);
  Log (
    "%a: DCTL %08x DSTS %08x (link state %d, speed %d, halted %d), HS_PHY_CTRL %08x, SS_PHY_CTRL %08x\n",
    When,
    MmioRead32 (DWC3_BASE + DWC3_DCTL),
    Dsts,
    (Dsts >> 18) & 0xF,
    Dsts & 7,
    (Dsts >> 22) & 1,
    MmioRead32 (QSCRATCH_BASE + HS_PHY_CTRL),
    MmioRead32 (QSCRATCH_BASE + SS_PHY_CTRL)
    );
}

// Send Data on EP0 (a control request's data stage), or a zero-length
// status stage when Length is 0
STATIC
EFI_STATUS
Ep0Send (
  IN EFI_USBFN_IO_PROTOCOL  *UsbFn,
  IN VOID                   *Data,
  IN UINTN                  Length
  )
{
  EFI_STATUS  Status;
  VOID        *Buffer;
  UINTN       Size;

  Status = UsbFn->AllocateTransferBuffer (UsbFn, MAX (Length, 64), &Buffer);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (Length > 0) {
    CopyMem (Buffer, Data, Length);
  }

  Size       = Length;
  mStatusOut = (Length > 0);
  return UsbFn->Transfer (UsbFn, 0, EfiUsbEndpointDirectionDeviceTx, &Size, Buffer);
}

// Refuse a control request (a protocol stall on EP0)
STATIC
EFI_STATUS
Ep0Stall (
  IN EFI_USBFN_IO_PROTOCOL  *UsbFn
  )
{
  BOOLEAN  Stall;

  Stall = TRUE;
  return UsbFn->SetEndpointStallState (UsbFn, 0, EfiUsbEndpointDirectionDeviceTx, &Stall);
}

// Standard requests the driver passes up: descriptors and the
// configuration. Anything else stalls
STATIC
VOID
HandleSetup (
  IN EFI_USBFN_IO_PROTOCOL   *UsbFn,
  IN EFI_USB_DEVICE_REQUEST  *Req,
  IN OUT BOOLEAN             *Configured
  )
{
  UINTN       Length;
  EFI_STATUS  Status;

  Log (
    "  setup: type %02x request %02x value %04x index %04x length %d\n",
    Req->RequestType,
    Req->Request,
    Req->Value,
    Req->Index,
    Req->Length
    );

  if ((Req->RequestType == USB_DEV_GET_DESCRIPTOR_REQ_TYPE) && (Req->Request == USB_REQ_GET_DESCRIPTOR)) {
    switch (Req->Value >> 8) {
      case USB_DESC_TYPE_DEVICE:
        Length = MIN (Req->Length, sizeof (mDevice));
        Status = Ep0Send (UsbFn, &mDevice, Length);
        break;
      case USB_DESC_TYPE_CONFIG:
        Length = MIN (Req->Length, sizeof (mConfig));
        Status = Ep0Send (UsbFn, &mConfig, Length);
        break;
      case USB_DESC_TYPE_STRING:
        // Only the language IDs: there are no other strings
        if ((Req->Value & 0xFF) == 0) {
          Length = MIN (Req->Length, sizeof (mLangIds));
          Status = Ep0Send (UsbFn, mLangIds, Length);
        } else {
          Status = Ep0Stall (UsbFn);
        }

        break;
      default:
        Status = Ep0Stall (UsbFn);
        break;
    }

    Log ("  -> %r\n", Status);
    return;
  }

  // Qualcomm's driver sets the address itself (DCFG) and passes the request
  // on for its status stage
  if ((Req->RequestType == USB_DEV_SET_ADDRESS_REQ_TYPE) && (Req->Request == USB_REQ_SET_ADDRESS)) {
    Status = Ep0Send (UsbFn, NULL, 0);
    Log ("  address %d -> %r\n", Req->Value, Status);
    return;
  }

  if ((Req->RequestType == USB_DEV_SET_CONFIGURATION_REQ_TYPE) && (Req->Request == USB_REQ_SET_CONFIG)) {
    Status      = Ep0Send (UsbFn, NULL, 0);
    *Configured = (Req->Value != 0);
    Log ("  configuration %d -> %r\n", Req->Value, Status);
    return;
  }

  Status = Ep0Stall (UsbFn);
  Log ("  stalled -> %r\n", Status);
}

// Wait for data from the Mac on the bulk OUT endpoint
STATIC
EFI_STATUS
QueueRx (
  IN EFI_USBFN_IO_PROTOCOL  *UsbFn,
  IN VOID                   *Buffer
  )
{
  UINTN  Size;

  Size = BULK_SIZE;
  return UsbFn->Transfer (UsbFn, BULK_EP, EfiUsbEndpointDirectionDeviceRx, &Size, Buffer);
}

EFI_STATUS
EFIAPI
UsbLinkMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS                       Status;
  EFI_LOADED_IMAGE_PROTOCOL        *Image;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_USBFN_IO_PROTOCOL            *UsbFn;
  MUIC_PROTOCOL                    *Muic;
  EFI_MEMORY_ATTRIBUTE_PROTOCOL    *Attributes;
  BOOLEAN                          Patched;
  EFI_RSC_HANDLER_PROTOCOL         *Rsc;
  EFI_USBFN_PORT_TYPE              Port;
  EFI_USB_INTERFACE_INFO           Interface;
  EFI_USB_INTERFACE_INFO           *Interfaces[1];
  EFI_USB_ENDPOINT_DESCRIPTOR      *Endpoints[2];
  EFI_USB_CONFIG_INFO              Config;
  EFI_USB_CONFIG_INFO              *Configs[1];
  EFI_USB_DEVICE_INFO              Device;
  EFI_USBFN_MESSAGE                Message;
  EFI_USBFN_MESSAGE_PAYLOAD        Payload;
  UINTN                            PayloadSize;
  UINT16                           MaxPacket;
  VOID                             *RxBuffer;
  VOID                             *TxBuffer;
  UINTN                            Size;
  BOOLEAN                          Configured;
  UINTN                            Events;

  Patched = FALSE;
  mLog    = AllocateZeroPool (LOG_SIZE);
  if (mLog == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  if (!EFI_ERROR (gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Image)) &&
      !EFI_ERROR (gBS->HandleProtocol (Image->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)))
  {
    mSelfBase = (UINTN)Image->ImageBase;
    mSelfSize = (UINTN)Image->ImageSize;
    Fs->OpenVolume (Fs, &mRoot);
  }

  ArmWatchdog ();
  Log ("UsbLink v18, watchdog armed (%d s)\n", WDT_SECONDS);
  Rsc    = NULL;
  Status = gBS->LocateProtocol (&gEfiRscHandlerProtocolGuid, NULL, (VOID **)&Rsc);
  if (!EFI_ERROR (Status)) {
    Status = Rsc->Register (StatusCodeHook, TPL_HIGH_LEVEL);
  }

  Log ("status code hook: %r\n", Status);
  Status = gBS->LocateProtocol (&gHardwareInterruptProtocolGuid, NULL, (VOID **)&mGic);
  if (!EFI_ERROR (Status)) {
    Status = mGic->RegisterInterruptSource (mGic, WDT_BARK_INTID, BarkHandler);
  }

  Log ("bark interrupt (%d s): %r\n", WDT_BARK_SECONDS, Status);
  if (!EFI_ERROR (Status)) {
    // Does the bark reach UEFI? A 1 s bark, waited for for up to 3 s
    mBarkTest = TRUE;
    MmioWrite32 (WDT_BASE + WDT_EN, 0);
    MmioWrite32 (WDT_BASE + WDT_RST, 1);
    MmioWrite32 (WDT_BASE + WDT_BARK_TIME, 32768);
    MmioWrite32 (WDT_BASE + WDT_EN, WDT_ENABLE | WDT_BARK_IRQ);
    for (mMs = 0; mMs < 3000 && !mBarked; mMs++) {
      gBS->Stall (1000);
    }

    Log ("  bark test: %a after %d ms\n", mBarked ? "barked" : "no bark", mMs);
    mBarkTest = FALSE;
    mBarked   = FALSE;
    mMs       = 0;
    ArmWatchdog ();
  }
  SaveLog ();
  Status = gBS->LocateProtocol (&gEfiUsbFunctionIoProtocolGuid, NULL, (VOID **)&UsbFn);
  Log ("USB function I/O protocol: %r\n", Status);
  SaveLog ();
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  Status = gBS->LocateProtocol (&mMuicGuid, NULL, (VOID **)&Muic);
  Log ("MUIC protocol: %r\n", Status);
  if (!EFI_ERROR (Status)) {
    Log ("  revision %lx; SetPath (USB)\n", Muic->Revision);
    SaveLog ();
    Log ("  SetPath -> %r\n", Muic->SetPath (MUIC_PATH_USB));
  }

  SaveLog ();

  // (Qualcomm's GetVendorIdProductId crashes here, before StartController)
  Log ("protocol revision %x; StartController\n", UsbFn->Revision);
  SaveLog ();

  Status = UsbFn->StartController (UsbFn);
  Log ("StartController -> %r\n", Status);
  SaveLog ();

  Log ("DetectPort\n");
  SaveLog ();
  Status = UsbFn->DetectPort (UsbFn, &Port);
  Log ("DetectPort -> %r, port type %d (1 SDP, 2 CDP, 3 DCP, 4 invalid DCP)\n", Status, Port);
  SaveLog ();

  if (!EFI_ERROR (UsbFn->GetEndpointMaxPacketSize (UsbFn, UsbEndpointBulk, UsbBusSpeedUnknown, &MaxPacket))) {
    Log ("bulk max packet at full speed: %d\n", MaxPacket);
  }

  Endpoints[0]                  = &mConfig.In;
  Endpoints[1]                  = &mConfig.Out;
  Interface.InterfaceDescriptor = &mConfig.Interface;
  Interface.EndpointDescriptorTable = Endpoints;
  Interfaces[0]                 = &Interface;
  Config.ConfigDescriptor       = &mConfig.Config;
  Config.InterfaceInfoTable     = Interfaces;
  Configs[0]                    = &Config;
  Device.DeviceDescriptor       = &mDevice;
  Device.ConfigInfoTable        = Configs;

  Log ("ConfigureEnableEndpoints\n");
  SaveLog ();
  Status = UsbFn->ConfigureEnableEndpoints (UsbFn, &Device);
  Log ("ConfigureEnableEndpoints (1209:0001, bulk 81/01) -> %r\n", Status);
  SaveLog ();
  if (EFI_ERROR (Status)) {
    goto Stop;
  }

  LogController ("configured");
  SaveLog ();
  MmioOr32 (QSCRATCH_BASE + HS_PHY_CTRL, UTMI_OTG_VBUS_VALID | SW_SESSVLD_SEL);
  MmioOr32 (QSCRATCH_BASE + SS_PHY_CTRL, LANE0_PWR_PRESENT);
  gBS->Stall (10 * 1000);
  LogController ("VBUS override set");
  SaveLog ();
  LogUsbBus ();
  SaveLog ();

  RxBuffer = NULL;
  TxBuffer = NULL;
  UsbFn->AllocateTransferBuffer (UsbFn, BULK_SIZE, &RxBuffer);
  UsbFn->AllocateTransferBuffer (UsbFn, BULK_SIZE, &TxBuffer);
  SaveLog ();

  mUsbFnBase = (UINTN)UsbFn->EventHandler - USBFN_EVENT_HANDLER_RVA;
  Log ("EventHandler at %p, so UsbfnDwc3Dxe at %lx; UsbLink at %lx\n", UsbFn->EventHandler, mUsbFnBase, mSelfBase);
  if (TRACE_DRIVER) {
    mStall     = gBS->Stall;
    gBS->Stall = StallHook;
  }

  Log (
    "driver's MmioRead32 %08x, MmioWrite32 %08x\n",
    *(UINT32 *)(mUsbFnBase + USBFN_MMIO_READ_RVA),
    *(UINT32 *)(mUsbFnBase + USBFN_MMIO_WRITE_RVA)
    );
  if (TRACE_DRIVER &&
      (*(UINT32 *)(mUsbFnBase + USBFN_MMIO_READ_RVA) == USBFN_MMIO_READ_WORD) &&
      (*(UINT32 *)(mUsbFnBase + USBFN_MMIO_WRITE_RVA) == USBFN_MMIO_WRITE_WORD))
  {
    Status = gBS->LocateProtocol (&gEfiMemoryAttributeProtocolGuid, NULL, (VOID **)&Attributes);
    if (!EFI_ERROR (Status)) {
      Status = Attributes->ClearMemoryAttributes (
                             Attributes,
                             (mUsbFnBase + USBFN_MMIO_READ_RVA) & ~(UINTN)EFI_PAGE_MASK,
                             2 * EFI_PAGE_SIZE,
                             EFI_MEMORY_RO
                             );
    }

    Log ("  code writable: %r\n", Status);
    PatchJump (mUsbFnBase + USBFN_MMIO_READ_RVA, mSavedRead, TraceRead);
    PatchJump (mUsbFnBase + USBFN_MMIO_WRITE_RVA, mSavedWrite, TraceWrite);
    Patched = TRUE;
    Log ("  patched\n");
  }

  SaveLog ();
  mQuiet = TRUE;
  Print (L"UsbLink: event loop, %d s, quiet\n", RUN_SECONDS);

  Configured = FALSE;
  Events     = 0;
  for (mMs = 0; mMs < RUN_SECONDS * 1000; mMs++) {
    MmioWrite32 (WDT_BASE + WDT_RST, 1);
    if (mMs % 5000 == 0) {
      Log ("%d events so far\n", Events);
      LogController ("now");
      SaveLog ();
    }

    PayloadSize = sizeof (Payload);
    if (mMs < 3) {
      Log ("EventHandler (call %d)\n", mMs);
      if (TRACE_DRIVER) {
        SaveLog ();
        mTrace = (mMs == 0);
      }
    }

    Status = UsbFn->EventHandler (UsbFn, &Message, &PayloadSize, &Payload);
    mTrace = FALSE;
    if (mMs < 3) {
      Log ("  -> %r, message %d\n", Status, Message);
    }

    if (EFI_ERROR (Status) || (Message == EfiUsbMsgNone)) {
      gBS->Stall (1000);
      continue;
    }

    Events++;
    Log ("event %a\n", (Message < ARRAY_SIZE (mMessages)) ? mMessages[Message] : "?");
    switch (Message) {
      case EfiUsbMsgSetupPacket:
        HandleSetup (UsbFn, &Payload.udr, &Configured);
        if (Configured && (RxBuffer != NULL)) {
          Log ("  waiting for data: %r\n", QueueRx (UsbFn, RxBuffer));
        }

        break;
      case EfiUsbMsgBusEventSpeed:
        Log ("  speed %d (2 full, 3 high, 4 super)\n", Payload.ubs);
        break;
      case EfiUsbMsgEndpointStatusChangedRx:
        Log ("  ep %d: %d bytes, status %d\n", Payload.utr.EndpointIndex, Payload.utr.BytesTransferred, Payload.utr.TransferStatus);
        if ((Payload.utr.EndpointIndex == BULK_EP) && (TxBuffer != NULL)) {
          Size = Payload.utr.BytesTransferred;
          CopyMem (TxBuffer, RxBuffer, Size);
          Log ("  echo -> %r\n", UsbFn->Transfer (UsbFn, BULK_EP, EfiUsbEndpointDirectionDeviceTx, &Size, TxBuffer));
          Log ("  waiting for data: %r\n", QueueRx (UsbFn, RxBuffer));
        }

        break;
      case EfiUsbMsgEndpointStatusChangedTx:
        Log ("  ep %d: %d bytes sent, status %d\n", Payload.utr.EndpointIndex, Payload.utr.BytesTransferred, Payload.utr.TransferStatus);
        if ((Payload.utr.EndpointIndex == 0) && mStatusOut) {
          // The control read's status stage: the host's zero-length OUT
          mStatusOut = FALSE;
          Size       = 0;
          Log ("  status stage -> %r\n", UsbFn->Transfer (UsbFn, 0, EfiUsbEndpointDirectionDeviceRx, &Size, mStatusBuffer));
        }

        break;
      default:
        break;
    }

  }

  Log ("%d events in %d s\n", Events, RUN_SECONDS);

Stop:
  Log ("StopController -> %r\n", UsbFn->StopController (UsbFn));

Done:
  mQuiet = FALSE;
  MmioWrite32 (WDT_BASE + WDT_EN, 0);
  mTrace = FALSE;
  if (Patched) {
    Unpatch (mUsbFnBase + USBFN_MMIO_READ_RVA, mSavedRead);
    Unpatch (mUsbFnBase + USBFN_MMIO_WRITE_RVA, mSavedWrite);
  }

  if (mGic != NULL) {
    mGic->RegisterInterruptSource (mGic, WDT_BARK_INTID, NULL);
  }

  if (mStall != NULL) {
    gBS->Stall = mStall;
  }

  if (Rsc != NULL) {
    Rsc->Unregister (StatusCodeHook);
  }

  SaveLog ();
  MmioWrite32 (WDT_BASE + WDT_EN, 0);
  Print (L"UsbLink: resetting\n");
  gBS->Stall (1000 * 1000);
  gRT->ResetSystem (EfiResetWarm, EFI_SUCCESS, 0, NULL);
  return EFI_SUCCESS;
}
