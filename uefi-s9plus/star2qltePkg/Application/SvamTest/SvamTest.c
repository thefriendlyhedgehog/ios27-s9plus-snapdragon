/** @file
  SvamTest: does what an OS loader does at the handover, and nothing else.

  Linux on arm64 maps UEFI's runtime regions 1:1 and never calls
  SetVirtualAddressMap, so on this phone only Windows does. This app gets
  the memory map, calls ExitBootServices, then SetVirtualAddressMap with
  every runtime region moved up by VIRTUAL_OFFSET (as Windows moves them to
  kernel addresses), then resets the phone through PSCI, without UEFI.
  RtLogDxe logs both calls and whether they return, to Lineage's pmsg area;
  U-Boot's marker brings Lineage back after the reset. If
  SetVirtualAddressMap hangs, the phone stays on this app's last line.

  With "fault" as its load options (rEFInd's "Fault test"), it reads an
  address nothing maps right after ExitBootServices instead, to check that
  RtLogDxe logs an exception there and resets the phone.
**/

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/LoadedImage.h>

// Far above the RAM, like the kernel addresses Windows uses
#define VIRTUAL_OFFSET     0x0000400000000000ULL
#define PSCI_SYSTEM_RESET  0x84000009
// Beyond the physical address range, so UEFI's page tables can't map it
#define UNMAPPED_ADDRESS   0x0000DEAD00000000ULL

STATIC
VOID
PsciSystemReset (
  VOID
  )
{
  register UINT64  X0 __asm__ ("x0") = PSCI_SYSTEM_RESET;

  __asm__ volatile ("smc #0" : "+r" (X0) : : "x1", "x2", "x3", "memory");
  for ( ; ;) {
  }
}

EFI_STATUS
EFIAPI
SvamTestMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_MEMORY_DESCRIPTOR  *Map;
  EFI_MEMORY_DESCRIPTOR  *Desc;
  EFI_MEMORY_DESCRIPTOR  *Virtual;
  UINTN                  MapSize;
  UINTN                  BufferSize;
  UINTN                  MapKey;
  UINTN                  DescSize;
  UINT32                 DescVersion;
  UINTN                  Index;
  UINTN                  Count;
  UINTN                      Try;
  EFI_STATUS                 Status;
  EFI_LOADED_IMAGE_PROTOCOL  *Image;
  BOOLEAN                    Fault;

  Fault = FALSE;
  if (!EFI_ERROR (gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Image)) &&
      (Image->LoadOptions != NULL) && (StrStr ((CHAR16 *)Image->LoadOptions, L"fault") != NULL))
  {
    Fault = TRUE;
  }

  // Room for the map to grow by the two allocations below
  MapSize = 0;
  gBS->GetMemoryMap (&MapSize, NULL, &MapKey, &DescSize, &DescVersion);
  BufferSize = MapSize + 16 * DescSize;
  Map        = AllocatePool (BufferSize);
  Virtual    = AllocatePool (BufferSize);
  if ((Map == NULL) || (Virtual == NULL)) {
    Print (L"SvamTest: out of memory\n");
    return EFI_OUT_OF_RESOURCES;
  }

  Print (L"SvamTest: ExitBootServices, then SetVirtualAddressMap; the phone resets if both return\n");

  // A loader may have to fetch the map again if ExitBootServices finds it
  // stale; only GetMemoryMap may be called in between
  for (Try = 0; Try < 4; Try++) {
    MapSize = BufferSize;
    Status  = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescSize, &DescVersion);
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

  if (Fault) {
    *(volatile UINT64 *)(UINTN)UNMAPPED_ADDRESS;
  }

  // The runtime regions, each moved up by VIRTUAL_OFFSET
  Count = 0;
  for (Index = 0; Index < MapSize / DescSize; Index++) {
    Desc = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Index * DescSize);
    if ((Desc->Attribute & EFI_MEMORY_RUNTIME) == 0) {
      continue;
    }

    CopyMem ((UINT8 *)Virtual + Count * DescSize, Desc, DescSize);
    ((EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Virtual + Count * DescSize))->VirtualStart = Desc->PhysicalStart + VIRTUAL_OFFSET;
    Count++;
  }

  gRT->SetVirtualAddressMap (Count * DescSize, DescSize, DescVersion, Virtual);

  // Runtime services now live at addresses nothing maps
  PsciSystemReset ();
  return EFI_SUCCESS;
}
