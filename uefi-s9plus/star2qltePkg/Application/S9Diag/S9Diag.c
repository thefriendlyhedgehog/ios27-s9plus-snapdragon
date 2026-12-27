/** @file
  S9Diag: what the S9+'s UEFI sees, read back from Lineage.

  Lists the RAM Qualcomm's firmware reports and the memory map UEFI hands an
  OS, the tables it hands an OS (ACPI for Windows, the DT for Linux, SMBIOS),
  the whole disks UEFI sees, every file system it mounted, with what's
  on each that matters for booting, and the microSD controller's registers. The report goes to the screen and
  to the card's free space after the ESP, where uefi-s9plus/card.sh reads it
  with dd. It writes nothing else, and only to the disk whose size is
  exactly the card's, past the ESP. (The key, raw-write and FAT-write tests
  of earlier versions did their job: see the README.)

  Runs once per report: if the report area already holds a report, it only
  prints it and returns, so a phone that comes back into UEFI doesn't loop.
  Otherwise it resets the phone when done.
**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/FileInfo.h>
#include <Guid/FileSystemInfo.h>
#include <Guid/Acpi.h>
#include <Guid/Fdt.h>
#include <Guid/SmBios.h>
#include <IndustryStandard/Acpi.h>

// The microSD slot's SD host controller (SDCC2), an SDHCI
#define SDC2_BASE        0x08804000

// The microSD card: 124669952 sectors of 512 bytes, ESP at 2048-2099199
#define CARD_BLOCKS      124669952ULL
#define REPORT_LBA       2099200ULL           // 64 KiB of report
#define REPORT_BLOCKS    128
#define REPORT_MAGIC     "S9DIAG v10\n"

// Qualcomm's RAM partition protocol (QcomPkg's EFIRamPartition.h), which
// SiliciumPkg's RamManagerDxe adds RAM from
#define RAM_PARTITION_PROTOCOL_GUID \
  { 0x5172FFB5, 0x4253, 0x7D51, { 0xC6, 0x41, 0xA7, 0x01, 0xF9, 0x73, 0x10, 0x3C } }

typedef struct {
  UINT64    Base;
  UINT64    AvailableLength;
} RAM_PARTITION_ENTRY;

typedef struct _RAM_PARTITION_PROTOCOL RAM_PARTITION_PROTOCOL;

struct _RAM_PARTITION_PROTOCOL {
  UINT64        Revision;
  EFI_STATUS    (EFIAPI *GetRamPartitionVersion)(RAM_PARTITION_PROTOCOL *This, UINT32 *Major, UINT32 *Minor);
  EFI_STATUS    (EFIAPI *GetHighestBankBit)(RAM_PARTITION_PROTOCOL *This, UINT32 *Bit);
  EFI_STATUS    (EFIAPI *GetRamPartitions)(RAM_PARTITION_PROTOCOL *This, RAM_PARTITION_ENTRY *Partitions, UINT32 *Count);
};

STATIC EFI_GUID  mRamPartitionGuid = RAM_PARTITION_PROTOCOL_GUID;

STATIC CHAR8                  *mReport;
STATIC UINTN                  mReportLen;
STATIC EFI_BLOCK_IO_PROTOCOL  *mCard;

// Save the report so far, so a step that hangs still leaves the ones before it
STATIC
EFI_STATUS
SaveReport (
  VOID
  )
{
  EFI_STATUS  Status;

  if (mCard == NULL) {
    return EFI_NOT_FOUND;
  }

  Status = mCard->WriteBlocks (mCard, mCard->Media->MediaId, REPORT_LBA, REPORT_BLOCKS * 512, mReport);
  mCard->FlushBlocks (mCard);
  return Status;
}

STATIC
VOID
Log (
  IN CONST CHAR8  *Format,
  ...
  )
{
  VA_LIST  Args;
  CHAR8    Line[512];
  UINTN    Len;

  VA_START (Args, Format);
  Len = AsciiVSPrint (Line, sizeof (Line), Format, Args);
  VA_END (Args);

  Print (L"%a", Line);
  if (mReportLen + Len < REPORT_BLOCKS * 512) {
    CopyMem (mReport + mReportLen, Line, Len);
    mReportLen += Len;
  }
}

// The microSD slot's SDHCI registers as UEFI leaves them. Windows' sdbus
// has only these to go by when it has no card-detect GPIO: Present State
// bit 16 (card inserted), 17 (state stable), 18 (card-detect pin level)
STATIC
VOID
ListSdHost (
  VOID
  )
{
  UINTN   Offset;
  UINT32  State;

  Log ("SDCC2 SDHCI registers at %x:\n", SDC2_BASE);
  for (Offset = 0; Offset < 0x100; Offset += 0x10) {
    Log (
      "  %02x: %08x %08x %08x %08x\n",
      Offset,
      MmioRead32 (SDC2_BASE + Offset),
      MmioRead32 (SDC2_BASE + Offset + 4),
      MmioRead32 (SDC2_BASE + Offset + 8),
      MmioRead32 (SDC2_BASE + Offset + 12)
      );
  }

  State = MmioRead32 (SDC2_BASE + 0x24);
  Log (
    "  present state %08x: card inserted %d, stable %d, CD pin %d; host control 1 %02x\n",
    State,
    (State >> 16) & 1,
    (State >> 17) & 1,
    (State >> 18) & 1,
    MmioRead8 (SDC2_BASE + 0x28)
    );
}

// Qualcomm's RAM partitions, then UEFI's memory map with neighbouring
// entries of the same type merged
STATIC
VOID
ListMemory (
  VOID
  )
{
  RAM_PARTITION_PROTOCOL  *RamPartition;
  RAM_PARTITION_ENTRY     *Partitions;
  UINT32                  Count;
  UINT32                  Major;
  UINT32                  Minor;
  EFI_MEMORY_DESCRIPTOR   *Map;
  EFI_MEMORY_DESCRIPTOR   *Desc;
  UINTN                   MapSize;
  UINTN                   MapKey;
  UINTN                   DescSize;
  UINT32                  DescVersion;
  UINTN                   Index;
  UINT64                  Start;
  UINT64                  End;
  UINT32                  Type;
  UINT64                  Usable;
  EFI_STATUS              Status;

  Status = gBS->LocateProtocol (&mRamPartitionGuid, NULL, (VOID **)&RamPartition);
  if (EFI_ERROR (Status)) {
    Log ("RAM partition protocol: %r\n", Status);
  } else {
    Major = Minor = 0;
    RamPartition->GetRamPartitionVersion (RamPartition, &Major, &Minor);
    Count  = 0;
    Status = RamPartition->GetRamPartitions (RamPartition, NULL, &Count);
    Log ("RAM partitions (table v%d.%d, revision %lx): %d, %r\n", Major, Minor, RamPartition->Revision, Count, Status);
    Partitions = (Count > 0) ? AllocateZeroPool (Count * sizeof (*Partitions)) : NULL;
    if ((Partitions != NULL) && !EFI_ERROR (RamPartition->GetRamPartitions (RamPartition, Partitions, &Count))) {
      for (Index = 0; Index < Count; Index++) {
        Log (
          "  %lx-%lx (%ld MB available)\n",
          Partitions[Index].Base,
          Partitions[Index].Base + Partitions[Index].AvailableLength - 1,
          Partitions[Index].AvailableLength / SIZE_1MB
          );
      }
    }

    if (Partitions != NULL) {
      FreePool (Partitions);
    }
  }

  MapSize = 0;
  Map     = NULL;
  Status  = gBS->GetMemoryMap (&MapSize, NULL, &MapKey, &DescSize, &DescVersion);
  if (Status == EFI_BUFFER_TOO_SMALL) {
    MapSize += 8 * DescSize;
    Map      = AllocatePool (MapSize);
    Status   = (Map == NULL) ? EFI_OUT_OF_RESOURCES : gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescSize, &DescVersion);
  }

  if (EFI_ERROR (Status)) {
    Log ("memory map: %r\n", Status);
    return;
  }

  // Types: 0 reserved, 1-2 loader, 3-4 boot services, 5-6 runtime,
  // 7 conventional, 9-10 ACPI, 11-12 MMIO
  Log ("memory map (%ld entries; merged by type):\n", (UINT64)(MapSize / DescSize));
  Usable = 0;
  Start  = End = 0;
  Type   = MAX_UINT32;
  for (Index = 0; Index <= MapSize / DescSize; Index++) {
    Desc = (Index < MapSize / DescSize) ? (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Index * DescSize) : NULL;
    if ((Desc != NULL) && (Desc->Type == Type) && (Desc->PhysicalStart == End)) {
      End += EFI_PAGES_TO_SIZE (Desc->NumberOfPages);
      continue;
    }

    if (Type != MAX_UINT32) {
      Log ("  %lx-%lx type %d\n", Start, End - 1, Type);
    }

    if (Desc != NULL) {
      Type  = Desc->Type;
      Start = Desc->PhysicalStart;
      End   = Start + EFI_PAGES_TO_SIZE (Desc->NumberOfPages);
      if ((Type >= EfiLoaderCode) && (Type <= EfiConventionalMemory) && (Type != EfiRuntimeServicesCode) && (Type != EfiRuntimeServicesData)) {
        Usable += EFI_PAGES_TO_SIZE (Desc->NumberOfPages);
      }
    }
  }

  Log ("  usable by an OS: %ld MB\n", Usable / SIZE_1MB);
  FreePool (Map);
  SaveReport ();
}

// One ACPI table: signature, length, revision, OEM IDs
STATIC
VOID
LogAcpiTable (
  IN CONST CHAR8                  *Indent,
  IN EFI_ACPI_DESCRIPTION_HEADER  *Table
  )
{
  CHAR8  Sig[5];
  CHAR8  OemId[7];
  CHAR8  OemTableId[9];

  CopyMem (Sig, &Table->Signature, 4);
  Sig[4] = 0;
  CopyMem (OemId, Table->OemId, 6);
  OemId[6] = 0;
  CopyMem (OemTableId, &Table->OemTableId, 8);
  OemTableId[8] = 0;
  Log ("%a%a at %lx, %d bytes, rev %d, '%a' '%a'\n", Indent, Sig, (UINT64)(UINTN)Table, Table->Length, Table->Revision, OemId, OemTableId);
}

// The tables UEFI hands an OS: ACPI (RSDP, every XSDT entry, the FADT's
// DSDT), the DT and SMBIOS
STATIC
VOID
ListOsTables (
  VOID
  )
{
  EFI_ACPI_2_0_ROOT_SYSTEM_DESCRIPTION_POINTER  *Rsdp;
  EFI_ACPI_DESCRIPTION_HEADER                   *Xsdt;
  EFI_ACPI_DESCRIPTION_HEADER                   *Table;
  EFI_ACPI_2_0_FIXED_ACPI_DESCRIPTION_TABLE     *Fadt;
  UINT64                                        Entry;
  UINTN                                         Count;
  UINTN                                         Index;
  VOID                                          *Fdt;
  VOID                                          *Smbios3;

  Rsdp    = NULL;
  Fdt     = NULL;
  Smbios3 = NULL;
  for (Index = 0; Index < gST->NumberOfTableEntries; Index++) {
    if (CompareGuid (&gST->ConfigurationTable[Index].VendorGuid, &gEfiAcpi20TableGuid)) {
      Rsdp = gST->ConfigurationTable[Index].VendorTable;
    } else if (CompareGuid (&gST->ConfigurationTable[Index].VendorGuid, &gFdtTableGuid)) {
      Fdt = gST->ConfigurationTable[Index].VendorTable;
    } else if (CompareGuid (&gST->ConfigurationTable[Index].VendorGuid, &gEfiSmbios3TableGuid)) {
      Smbios3 = gST->ConfigurationTable[Index].VendorTable;
    }
  }

  Log ("configuration tables: %d; DT %a, SMBIOS 3 %a\n", gST->NumberOfTableEntries, Fdt ? "yes" : "no", Smbios3 ? "yes" : "no");
  if (Rsdp == NULL) {
    Log ("no ACPI 2.0 tables\n");
    SaveReport ();
    return;
  }

  Log ("ACPI: RSDP at %lx, rev %d, XSDT at %lx\n", (UINT64)(UINTN)Rsdp, Rsdp->Revision, Rsdp->XsdtAddress);
  Xsdt = (EFI_ACPI_DESCRIPTION_HEADER *)(UINTN)Rsdp->XsdtAddress;
  if ((Xsdt == NULL) || (Xsdt->Signature != EFI_ACPI_2_0_EXTENDED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE)) {
    Log ("  no XSDT\n");
    SaveReport ();
    return;
  }

  Count = (Xsdt->Length - sizeof (*Xsdt)) / sizeof (UINT64);
  for (Index = 0; Index < Count; Index++) {
    // XSDT entries are 64-bit and only 4-byte aligned
    CopyMem (&Entry, (UINT8 *)Xsdt + sizeof (*Xsdt) + Index * sizeof (UINT64), sizeof (Entry));
    Table = (EFI_ACPI_DESCRIPTION_HEADER *)(UINTN)Entry;
    LogAcpiTable ("  ", Table);
    if (Table->Signature == EFI_ACPI_2_0_FIXED_ACPI_DESCRIPTION_TABLE_SIGNATURE) {
      Fadt  = (EFI_ACPI_2_0_FIXED_ACPI_DESCRIPTION_TABLE *)Table;
      Table = (EFI_ACPI_DESCRIPTION_HEADER *)(UINTN)((Fadt->XDsdt != 0) ? Fadt->XDsdt : Fadt->Dsdt);
      if (Table != NULL) {
        LogAcpiTable ("    ", Table);
      }
    }
  }

  SaveReport ();
}

// Every file system UEFI mounted: path, label, and what's on it that matters
// here (a default boot loader, U-Boot's OS directory on /cache)
STATIC
VOID
ListFileSystems (
  VOID
  )
{
  EFI_HANDLE                       *Handles;
  UINTN                            HandleCount;
  UINTN                            Index;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Root;
  EFI_FILE_PROTOCOL                *File;
  EFI_FILE_SYSTEM_INFO             *FsInfo;
  EFI_FILE_INFO                    *Entry;
  UINTN                            Size;
  CHAR16                           *PathText;
  EFI_STATUS                       Status;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &HandleCount, &Handles))) {
    Log ("no file systems\n");
    return;
  }

  FsInfo = AllocateZeroPool (SIZE_4KB);
  Entry  = AllocateZeroPool (SIZE_4KB);
  if ((FsInfo == NULL) || (Entry == NULL)) {
    return;
  }

  Log ("%d file systems:\n", HandleCount);
  for (Index = 0; Index < HandleCount; Index++) {
    PathText = ConvertDevicePathToText (DevicePathFromHandle (Handles[Index]), TRUE, TRUE);
    Log ("%2d %s\n", Index, (PathText != NULL) ? PathText : L"(no device path)");
    if (PathText != NULL) {
      FreePool (PathText);
    }

    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) ||
        EFI_ERROR (Status = Fs->OpenVolume (Fs, &Root)))
    {
      Log ("   can't open\n");
      continue;
    }

    Size = SIZE_4KB;
    if (!EFI_ERROR (Root->GetInfo (Root, &gEfiFileSystemInfoGuid, &Size, FsInfo))) {
      Log (
        "   label '%s', %ld MB, %a\n",
        FsInfo->VolumeLabel,
        FsInfo->VolumeSize / SIZE_1MB,
        FsInfo->ReadOnly ? "read-only" : "read-write"
        );
    }

    if (!EFI_ERROR (Root->Open (Root, &File, L"\\EFI\\BOOT\\BOOTAA64.EFI", EFI_FILE_MODE_READ, 0))) {
      Log ("   has \\EFI\\BOOT\\BOOTAA64.EFI\n");
      File->Close (File);
    }

    if (!EFI_ERROR (Root->Open (Root, &File, L"\\uboot\\os", EFI_FILE_MODE_READ, 0))) {
      Log ("   \\uboot\\os:");
      for ( ; ;) {
        Size = SIZE_4KB;
        if (EFI_ERROR (File->Read (File, &Size, Entry)) || (Size == 0)) {
          break;
        }

        if (Entry->FileName[0] != L'.') {
          Log (" %s", Entry->FileName);
        }
      }

      Log ("\n");
      File->Close (File);
    }

    Root->Close (Root);
  }

  FreePool (FsInfo);
  FreePool (Entry);
  SaveReport ();
}

EFI_STATUS
EFIAPI
S9DiagMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS             Status;
  EFI_HANDLE             *Handles;
  UINTN                  HandleCount;
  UINTN                  Index;
  EFI_BLOCK_IO_PROTOCOL  *BlockIo;
  EFI_BLOCK_IO_PROTOCOL  *Card;
  EFI_BLOCK_IO_MEDIA     *Media;
  EFI_DEVICE_PATH        *DevicePath;
  CHAR16                 *PathText;
  UINTN                  Partitions;
  UINT8                  *Existing;

  mReport = AllocatePages (EFI_SIZE_TO_PAGES (REPORT_BLOCKS * 512));
  if (mReport == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  ZeroMem (mReport, REPORT_BLOCKS * 512);
  mReportLen = 0;
  Card       = NULL;
  Partitions = 0;

  Log (REPORT_MAGIC);
  Log ("firmware: %s rev %x\n", gST->FirmwareVendor, gST->FirmwareRevision);

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &HandleCount, &Handles);
  if (EFI_ERROR (Status)) {
    Log ("no Block I/O handles: %r\n", Status);
    HandleCount = 0;
  }

  Log ("whole disks:\n");
  for (Index = 0; Index < HandleCount; Index++) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiBlockIoProtocolGuid, (VOID **)&BlockIo))) {
      continue;
    }

    Media = BlockIo->Media;
    if (Media->LogicalPartition) {
      Partitions++;
      continue;
    }

    DevicePath = DevicePathFromHandle (Handles[Index]);
    PathText   = (DevicePath != NULL) ? ConvertDevicePathToText (DevicePath, TRUE, TRUE) : NULL;
    Log (
      "  %ld x %d bytes, %a%a%a\n    %s\n",
      Media->LastBlock + 1,
      Media->BlockSize,
      Media->RemovableMedia ? "removable " : "",
      Media->MediaPresent ? "" : "no-media ",
      Media->ReadOnly ? "read-only " : "",
      (PathText != NULL) ? PathText : L"(no device path)"
      );

    if (PathText != NULL) {
      FreePool (PathText);
    }

    if ((Media->BlockSize == 512) && (Media->LastBlock + 1 == CARD_BLOCKS)) {
      Card = BlockIo;
    }
  }

  Log ("%d partitions on them\n", Partitions);

  if (Card == NULL) {
    Log ("microSD card (%ld blocks) not found, so no report on it\n", CARD_BLOCKS);
    goto Done;
  }

  // Already ran: show the old report's first line and stop, so a phone that
  // comes back into UEFI doesn't log and reset in a loop
  Existing = AllocatePages (1);
  if ((Existing != NULL) &&
      !EFI_ERROR (Card->ReadBlocks (Card, Card->Media->MediaId, REPORT_LBA, 512, Existing)) &&
      (CompareMem (Existing, "S9DIAG", 6) == 0))
  {
    Print (L"S9Diag: a report is already on the card (card.sh logs reads and clears it); not resetting\n");
    return EFI_SUCCESS;
  }

  mCard = Card;
  SaveReport ();
  ListMemory ();
  ListOsTables ();
  ListFileSystems ();
  ListSdHost ();

Done:
  Log ("end of report\n");
  if (mCard != NULL) {
    Print (L"S9Diag: report written to the card: %r\n", SaveReport ());
  }

  Print (L"S9Diag: resetting in 2 s\n");
  gBS->Stall (2 * 1000 * 1000);
  gRT->ResetSystem (EfiResetWarm, EFI_SUCCESS, 0, NULL);
  return EFI_SUCCESS;
}
