/** @file
  UsbStartDxe: the S9+'s USB port ready for an OS's USB function stack.

  Windows' ufxsynopsys drives the DWC3 controller as a device but knows
  nothing of what is around it on the S9+, so at ReadyToBoot (before the
  boot manager, so also before UsbLink, which then finds it all done) this
  driver does what UsbLink found the port needs:

  - The MAX77705's D+/D- switch to USB (Samsung's MuicDxe opens it at init),
    through MuicDxe's own protocol: its second function is the chip's
    SetPath, path 1 is USB, and it takes no This.
  - A stream match for USB's SMMU stream (SID 0x740), which has none: the
    apps SMMU faults unmatched streams, and the controller's first DMA then
    stops the phone. Samsung's hypervisor turns a bypass S2CR into a fault,
    so USB shares the SD card's S2CR (the group matching SID 0xA0, whose
    DMA works).
  - The controller started through Qualcomm's USB function protocol, which
    brings up its clocks and PHYs (UsbConfigDxe), and the VBUS override in
    QSCRATCH set, since VBUS goes to the MAX77705 and not to the PMIC the
    driver asks (as Lineage's dwc3-msm.c does on a cable event).

  UsbConfigDxe undoes part of that at ExitBootServices (UsbConfigCoresDeinit):
  it puts the HS PHY in non-driving mode (SSUsb1SetPhyNonDrivingMode, 0x23
  to the QUSB2 PHY's PWR_CTRL1), and asks HALIOMMU to detach USB. Windows'
  generic driver doesn't know the PHY, so this driver's own ExitBootServices
  handler puts back the PHY register as it was at ReadyToBoot and checks the
  rest. Both are TPL_CALLBACK, and the DXE core signals a group's newest
  event first, so this one has to be created before UsbConfigDxe's: the
  driver is in the APRIORI list, ahead of Qualcomm's.
**/

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/UsbFunctionIo.h>

// Samsung's MuicDxe protocol (its FILE_GUID): Revision, then four functions;
// the second sets the MAX77705's D+/D- switch
#define MUIC_PROTOCOL_GUID \
  { 0x2CC73155, 0xA1F9, 0x4C4B, { 0x88, 0xE2, 0xCA, 0xF9, 0x39, 0x0E, 0x12, 0x6A } }
#define MUIC_PATH_USB  1

typedef EFI_STATUS (EFIAPI *MUIC_FUNCTION)(UINTN Arg);

typedef struct {
  UINT64           Revision;
  MUIC_FUNCTION    Get0;
  MUIC_FUNCTION    SetPath;
  MUIC_FUNCTION    Get2;
  MUIC_FUNCTION    Get3;
} MUIC_PROTOCOL;

// The apps SMMU (SMMUv2): stream match groups and their S2CRs
#define SMMU_BASE   0x15000000
#define SMMU_IDR0   0x20
#define SMMU_SMR    0x800
#define SMMU_S2CR   0xC00
#define SMR_VALID   BIT31
#define USB_SID     0x740
#define SDC2_SID    0xA0

// DWC3's QSCRATCH block: the VBUS override
#define QSCRATCH_BASE        0x0A6F8800
#define HS_PHY_CTRL          0x10
#define SS_PHY_CTRL          0x30
#define UTMI_OTG_VBUS_VALID  BIT20
#define SW_SESSVLD_SEL       BIT28
#define LANE0_PWR_PRESENT    BIT24

// The QUSB2 HS PHY's PWR_CTRL1, which UsbConfigDxe sets to 0x23 at exit
#define QUSB2_PWR_CTRL1  0x088E2210

STATIC EFI_GUID   mMuicGuid = MUIC_PROTOCOL_GUID;
STATIC EFI_EVENT  mReadyToBootEvent;
STATIC EFI_EVENT  mExitBootServicesEvent;
STATIC UINT32     mPhyPwrCtrl1;
STATIC BOOLEAN    mStarted;

// Does a valid stream match group take this SID?
STATIC
BOOLEAN
SmrMatches (
  IN UINT32  Smr,
  IN UINT32  Sid
  )
{
  return ((Smr & SMR_VALID) != 0) && ((((Smr & 0x7FFF) ^ Sid) & ~((Smr >> 16) & 0x7FFF) & 0x7FFF) == 0);
}

STATIC
VOID
MatchUsbStream (
  VOID
  )
{
  UINTN   Groups;
  UINTN   Index;
  UINTN   Free;
  UINT32  Smr;
  UINT32  SdS2cr;

  Groups = MmioRead32 (SMMU_BASE + SMMU_IDR0) & 0xFF;
  Free   = MAX_UINTN;
  SdS2cr = MAX_UINT32;
  for (Index = 0; Index < Groups; Index++) {
    Smr = MmioRead32 (SMMU_BASE + SMMU_SMR + 4 * Index);
    if (SmrMatches (Smr, USB_SID)) {
      DEBUG ((DEBUG_INFO, "UsbStartDxe: USB's stream already matched by group %d\n", Index));
      return;
    }

    if (SmrMatches (Smr, SDC2_SID)) {
      SdS2cr = MmioRead32 (SMMU_BASE + SMMU_S2CR + 4 * Index);
    } else if (((Smr & SMR_VALID) == 0) && (Free == MAX_UINTN)) {
      Free = Index;
    }
  }

  if ((Free == MAX_UINTN) || (SdS2cr == MAX_UINT32)) {
    DEBUG ((DEBUG_ERROR, "UsbStartDxe: no free stream match group, or none for the SD card\n"));
    return;
  }

  // The S2CR first, so the stream never matches a half-made entry
  MmioWrite32 (SMMU_BASE + SMMU_S2CR + 4 * Free, SdS2cr);
  MmioWrite32 (SMMU_BASE + SMMU_SMR + 4 * Free, SMR_VALID | USB_SID);
  DEBUG ((DEBUG_INFO, "UsbStartDxe: group %d for USB, S2CR %08x\n", Free, SdS2cr));
}

STATIC
VOID
SetVbusOverride (
  VOID
  )
{
  MmioOr32 (QSCRATCH_BASE + HS_PHY_CTRL, UTMI_OTG_VBUS_VALID | SW_SESSVLD_SEL);
  MmioOr32 (QSCRATCH_BASE + SS_PHY_CTRL, LANE0_PWR_PRESENT);
}

STATIC
VOID
EFIAPI
OnExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (!mStarted) {
    return;
  }

  DEBUG ((
    DEBUG_INFO,
    "UsbStartDxe: at exit PHY PWR_CTRL1 %08x, back to %08x\n",
    MmioRead32 (QUSB2_PWR_CTRL1),
    mPhyPwrCtrl1
    ));
  MmioWrite32 (QUSB2_PWR_CTRL1, mPhyPwrCtrl1);
  MatchUsbStream ();
  SetVbusOverride ();
}

STATIC
VOID
EFIAPI
OnReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS             Status;
  MUIC_PROTOCOL          *Muic;
  EFI_USBFN_IO_PROTOCOL  *UsbFn;

  gBS->CloseEvent (Event);

  Status = gBS->LocateProtocol (&mMuicGuid, NULL, (VOID **)&Muic);
  if (!EFI_ERROR (Status)) {
    Status = Muic->SetPath (MUIC_PATH_USB);
  }

  DEBUG ((DEBUG_INFO, "UsbStartDxe: USB switch: %r\n", Status));

  MatchUsbStream ();

  Status = gBS->LocateProtocol (&gEfiUsbFunctionIoProtocolGuid, NULL, (VOID **)&UsbFn);
  if (!EFI_ERROR (Status)) {
    Status = UsbFn->StartController (UsbFn);
  }

  DEBUG ((DEBUG_INFO, "UsbStartDxe: StartController: %r\n", Status));

  SetVbusOverride ();

  mPhyPwrCtrl1 = MmioRead32 (QUSB2_PWR_CTRL1);
  mStarted     = TRUE;
  DEBUG ((DEBUG_INFO, "UsbStartDxe: PHY PWR_CTRL1 %08x\n", mPhyPwrCtrl1));
}

EFI_STATUS
EFIAPI
UsbStartDxeEntry (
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
