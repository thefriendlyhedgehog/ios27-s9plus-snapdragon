/** @file
  MmuOffTest: does turning the MMU off at EL1 after ExitBootServices work on the S9+?

  DarwinBoot does exactly that before it branches to XNU, and the first XNU
  boot stopped at its green bar. This app calls ExitBootServices, then runs
  DarwinBoot's sequence on itself: clean the data cache to PoC, invalidate the
  instruction cache, clear SCTLR_EL1 M, C and I, flush the TLB. With the MMU
  off it writes "!S9MMUOF" into the last 8 bytes of the pmsg area's first
  1 KiB block and its copy (0xA13C07F8 and 0xA13C0BF8, which survives a
  reset, as RtLogDxe's MARK builds use), and resets through PSCI.

  Marker in pmsg-ramoops-0 after the reset: the MMU-off sequence works here.
  No marker: RtLogDxe's watchdog ended the run 30 s after ExitBootServices.
  On the card as EFI/UniXNU/MmuOffTest.efi; rEFInd's scan lists it (REFIND=MmuOffTest).
**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>

VOID EFIAPI MmuOffMark (UINT64 Mark, UINT64 Copy);

EFI_STATUS
EFIAPI
MmuOffTestMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS             Status;
  EFI_MEMORY_DESCRIPTOR  *Map;
  UINTN                  Size;
  UINTN                  Key;
  UINTN                  DescriptorSize;
  UINT32                 Version;
  UINTN                  Attempt;

  Print (L"MmuOffTest: ExitBootServices, then the MMU off and a pmsg marker; then a reset\n");
  for (Attempt = 0; Attempt < 2; Attempt++) {
    Size = 0;
    Map  = NULL;
    gBS->GetMemoryMap (&Size, NULL, &Key, &DescriptorSize, &Version);
    Size += 4 * EFI_PAGE_SIZE;
    Map   = AllocatePool (Size);
    if (Map == NULL) {
      return EFI_OUT_OF_RESOURCES;
    }

    Status = gBS->GetMemoryMap (&Size, Map, &Key, &DescriptorSize, &Version);
    if (!EFI_ERROR (Status)) {
      Status = gBS->ExitBootServices (ImageHandle, Key);
    }

    if (!EFI_ERROR (Status)) {
      MmuOffMark (0xA13C07F8, 0xA13C0BF8);
    }

    FreePool (Map);
  }

  Print (L"MmuOffTest: ExitBootServices failed: %r\n", Status);
  return Status;
}
