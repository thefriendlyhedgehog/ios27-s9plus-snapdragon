/** @file
  S9Log: start UniXNU with its log and DarwinBoot's going to Lineage's pmsg area.

  UniXNU logs only to an EFI_SERIAL_IO_PROTOCOL, which the S9+ doesn't have,
  and DarwinBoot prints to the console. uefi-s9plus's RtLogDxe already saves
  every DEBUG error reported before ExitBootServices to pmsg, where Lineage
  reads it (pmsg-unpack.py). So this app installs a Serial I/O protocol and
  wraps the console's OutputString, and turns each line written to either
  into a DEBUG error, then starts \EFI\UniXNU\UniXNU.efi from its own volume.
  rEFInd starts this app instead of UniXNU.efi. Before that it logs UEFI's
  free memory runs, which bound the window DarwinBoot can give XNU, reserves
  XNU's panic buffer, and logs (only reads) the UFS state UEFI's UFSDxe leaves
  for XNU's UFS driver to adopt.

  The Serial I/O protocol has no device path, so no terminal driver binds to
  it. At ExitBootServices it stops reporting (status codes are a boot service
  path here) but still passes console text on, as DarwinBoot expects.
**/

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SerialIo.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/BlockIo.h>
#include <Protocol/PartitionInfo.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>

#define LINE_MAX  100   // RtLogDxe's lines are 160 bytes with its time and GUID

#define PANIC_BUFFER       0xAA000000
#define PANIC_BUFFER_SIZE  SIZE_512KB
#define UFS_DMA            0xAA100000
#define UFS_DMA_SIZE       SIZE_1MB

typedef struct {
  CHAR8  Text[LINE_MAX + 1];
  UINTN  Len;
} LINE;

STATIC LINE                  mSerialLine;
STATIC LINE                  mConLine;
STATIC BOOLEAN               mStopped;
STATIC BOOLEAN               mReporting;   // a status code handler that prints to the console comes back here
STATIC EFI_EVENT             mExitBootServicesEvent;
STATIC EFI_TEXT_STRING       mOutputString;
STATIC EFI_TEXT_STRING       mErrOutputString;
STATIC EFI_SERIAL_IO_MODE    mSerialMode = { 0, 0, 115200, 0, 8, NoParity, OneStopBit };

STATIC
VOID
Flush (
  IN OUT LINE  *Line
  )
{
  if ((Line->Len > 0) && !mStopped) {
    Line->Text[Line->Len] = '\0';
    mReporting = TRUE;
    DEBUG ((DEBUG_ERROR, "%a\n", Line->Text));
    mReporting = FALSE;
  }

  Line->Len = 0;
}

STATIC
VOID
Put (
  IN OUT LINE  *Line,
  IN     CHAR8  Char
  )
{
  if (mReporting) {
    return;
  }

  if (Char == '\n') {
    Flush (Line);
  } else if (Char == '\r') {
    // UniXNU and Print end lines with \r\n
  } else {
    if (Line->Len == LINE_MAX) {
      Flush (Line);
    }

    Line->Text[Line->Len++] = ((Char < ' ') || (Char > '~')) ? '.' : Char;
  }
}

STATIC
EFI_STATUS
EFIAPI
SerialReset (
  IN EFI_SERIAL_IO_PROTOCOL  *This
  )
{
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
SerialSetAttributes (
  IN EFI_SERIAL_IO_PROTOCOL  *This,
  IN UINT64                  BaudRate,
  IN UINT32                  ReceiveFifoDepth,
  IN UINT32                  Timeout,
  IN EFI_PARITY_TYPE         Parity,
  IN UINT8                   DataBits,
  IN EFI_STOP_BITS_TYPE      StopBits
  )
{
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
SerialSetControl (
  IN EFI_SERIAL_IO_PROTOCOL  *This,
  IN UINT32                  Control
  )
{
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
SerialGetControl (
  IN  EFI_SERIAL_IO_PROTOCOL  *This,
  OUT UINT32                  *Control
  )
{
  *Control = EFI_SERIAL_INPUT_BUFFER_EMPTY;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
SerialWrite (
  IN     EFI_SERIAL_IO_PROTOCOL  *This,
  IN OUT UINTN                   *BufferSize,
  IN     VOID                    *Buffer
  )
{
  UINTN  Index;

  for (Index = 0; Index < *BufferSize; Index++) {
    Put (&mSerialLine, ((CHAR8 *)Buffer)[Index]);
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
SerialRead (
  IN     EFI_SERIAL_IO_PROTOCOL  *This,
  IN OUT UINTN                   *BufferSize,
  OUT    VOID                    *Buffer
  )
{
  *BufferSize = 0;
  return EFI_TIMEOUT;
}

STATIC EFI_SERIAL_IO_PROTOCOL  mSerial = {
  EFI_SERIAL_IO_PROTOCOL_REVISION,
  SerialReset,
  SerialSetAttributes,
  SerialSetControl,
  SerialGetControl,
  SerialWrite,
  SerialRead,
  &mSerialMode
};

STATIC
VOID
Tee (
  IN CONST CHAR16  *String
  )
{
  for ( ; *String != L'\0'; String++) {
    Put (&mConLine, (*String < 0x80) ? (CHAR8)*String : '?');
  }
}

STATIC
EFI_STATUS
EFIAPI
TeeOutputString (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN CHAR16                           *String
  )
{
  Tee (String);
  return mOutputString (This, String);
}

STATIC
EFI_STATUS
EFIAPI
TeeErrOutputString (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN CHAR16                           *String
  )
{
  Tee (String);
  return mErrOutputString (This, String);
}

// The free runs DarwinBoot can place XNU's window in ([payload.adt] owned_memory_size), as
// they are before UniXNU loads the kernel: every conventional run of 64 MiB or more.
STATIC
VOID
LogFreeRuns (
  VOID
  )
{
  EFI_MEMORY_DESCRIPTOR  *Map;
  EFI_MEMORY_DESCRIPTOR  *Descriptor;
  UINTN                  Size;
  UINTN                  Key;
  UINTN                  Stride;
  UINT32                 Version;
  UINTN                  Offset;
  UINT64                 Free;

  Size = 0;
  Map  = NULL;
  if (gBS->GetMemoryMap (&Size, NULL, &Key, &Stride, &Version) != EFI_BUFFER_TOO_SMALL) {
    return;
  }

  Size += 8 * Stride;
  Map   = AllocatePool (Size);
  if ((Map == NULL) || EFI_ERROR (gBS->GetMemoryMap (&Size, Map, &Key, &Stride, &Version))) {
    DEBUG ((DEBUG_ERROR, "S9LOG: no memory map\n"));
    if (Map != NULL) {
      FreePool (Map);
    }

    return;
  }

  Free = 0;
  for (Offset = 0; Offset + Stride <= Size; Offset += Stride) {
    Descriptor = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Offset);
    if (Descriptor->Type != EfiConventionalMemory) {
      continue;
    }

    Free += EFI_PAGES_TO_SIZE (Descriptor->NumberOfPages);
    if (EFI_PAGES_TO_SIZE (Descriptor->NumberOfPages) >= SIZE_64MB) {
      DEBUG ((
        DEBUG_ERROR,
        "S9LOG: free %lx-%lx (%ld MiB)\n",
        Descriptor->PhysicalStart,
        Descriptor->PhysicalStart + EFI_PAGES_TO_SIZE (Descriptor->NumberOfPages),
        EFI_PAGES_TO_SIZE (Descriptor->NumberOfPages) / SIZE_1MB
        ));
    }
  }

  DEBUG ((DEBUG_ERROR, "S9LOG: %ld MiB free in all\n", Free / SIZE_1MB));
  FreePool (Map);
}

// XNU's panic buffer (UniXNU-star2qlte/patches/xnu/s9-panic-region.patch, which has the same
// address and size), kept from UEFI so nothing is there when XNU clears it. It sits in the lower
// free run, which DarwinBoot's window no longer uses.
STATIC
VOID
ReservePanicBuffer (
  VOID
  )
{
  EFI_PHYSICAL_ADDRESS  Address;
  EFI_STATUS            Status;

  Address = PANIC_BUFFER;
  Status  = gBS->AllocatePages (AllocateAddress, EfiReservedMemoryType, EFI_SIZE_TO_PAGES (PANIC_BUFFER_SIZE), &Address);
  DEBUG ((DEBUG_ERROR, "S9LOG: panic buffer %lx-%lx: %r\n", PANIC_BUFFER, PANIC_BUFFER + PANIC_BUFFER_SIZE, Status));

  // The UFS probe's DMA memory (UniXNU-star2qlte/package/Sdm845UfsProbe.cpp, kDmaBase), the same
  // way: XNU's window is all above 4 GiB
  Address = UFS_DMA;
  Status  = gBS->AllocatePages (AllocateAddress, EfiReservedMemoryType, EFI_SIZE_TO_PAGES (UFS_DMA_SIZE), &Address);
  DEBUG ((DEBUG_ERROR, "S9LOG: ufs dma %lx-%lx: %r\n", UFS_DMA, UFS_DMA + UFS_DMA_SIZE, Status));
}

// SDM845's UFS as UEFI leaves it, for the XNU UFS driver (milestone 3), read only. Offsets from
// mainline Linux 7.3: gcc-sdm845.c (the UFS_PHY branches and GDSC), sdm845.dtsi (ufshc@1d84000,
// apps_smmu@15000000 with the UFS stream 0x100 and mask 0xf), and the UFSHCI and ARM SMMUv2
// register maps. All three are in uefi-s9plus's MMIO map.
#define GCC_BASE   0x00100000
#define UFS_HC     0x01D84000
#define APPS_SMMU  0x15000000
#define UFS_STREAM 0x100
#define UFS_MASK   0xF

STATIC
VOID
LogUfs (
  VOID
  )
{
  UINT32  Idr0;
  UINT32  Idr1;
  UINT32  Smr;
  UINT32  S2cr;
  UINT32  Bank;
  UINTN   Pages;
  UINTN   Groups;
  UINTN   Index;
  UINTN   Valid;

  DEBUG ((
    DEBUG_ERROR,
    "S9LOG: ufs gcc gdsc %x axi %x ahb %x unipro %x ice %x aux %x aggre %x\n",
    MmioRead32 (GCC_BASE + 0x77004),
    MmioRead32 (GCC_BASE + 0x7700c),
    MmioRead32 (GCC_BASE + 0x77010),
    MmioRead32 (GCC_BASE + 0x77054),
    MmioRead32 (GCC_BASE + 0x77058),
    MmioRead32 (GCC_BASE + 0x7708c),
    MmioRead32 (GCC_BASE + 0x82024)
    ));
  DEBUG ((
    DEBUG_ERROR,
    "S9LOG: ufs gcc txs0 %x rxs0 %x rxs1 %x\n",
    MmioRead32 (GCC_BASE + 0x77014),
    MmioRead32 (GCC_BASE + 0x77018),
    MmioRead32 (GCC_BASE + 0x770a8)
    ));
  if (!(MmioRead32 (GCC_BASE + 0x7700c) & 1) || !(MmioRead32 (GCC_BASE + 0x77010) & 1)) {
    // An unclocked controller doesn't answer reads
    DEBUG ((DEBUG_ERROR, "S9LOG: ufs host clocks off, not read\n"));
  } else {
    DEBUG ((
      DEBUG_ERROR,
      "S9LOG: ufs hc cap %x ver %x is %x ie %x hcs %x hce %x\n",
      MmioRead32 (UFS_HC + 0x00),
      MmioRead32 (UFS_HC + 0x08),
      MmioRead32 (UFS_HC + 0x20),
      MmioRead32 (UFS_HC + 0x24),
      MmioRead32 (UFS_HC + 0x30),
      MmioRead32 (UFS_HC + 0x34)
      ));
    DEBUG ((
      DEBUG_ERROR,
      "S9LOG: ufs utrl %x:%x db %x rsr %x utmrl %x:%x rsr %x\n",
      MmioRead32 (UFS_HC + 0x54),
      MmioRead32 (UFS_HC + 0x50),
      MmioRead32 (UFS_HC + 0x58),
      MmioRead32 (UFS_HC + 0x60),
      MmioRead32 (UFS_HC + 0x74),
      MmioRead32 (UFS_HC + 0x70),
      MmioRead32 (UFS_HC + 0x80)
      ));
  }

  Idr0  = MmioRead32 (APPS_SMMU + 0x20);
  Idr1  = MmioRead32 (APPS_SMMU + 0x24);
  Pages = (UINTN)1 << (((Idr1 >> 28) & 7) + 1);
  DEBUG ((
    DEBUG_ERROR,
    "S9LOG: smmu scr0 %x idr0 %x idr1 %x idr2 %x\n",
    MmioRead32 (APPS_SMMU + 0x0),
    Idr0,
    Idr1,
    MmioRead32 (APPS_SMMU + 0x28)
    ));
  if (Idr1 & BIT31) {
    // 64 KiB SMMU pages: the context banks aren't where this expects them
    return;
  }

  Groups = Idr0 & 0xFF;
  Valid  = 0;
  for (Index = 0; Index < Groups; Index++) {
    Smr = MmioRead32 (APPS_SMMU + 0x800 + 4 * Index);
    if (!(Smr & BIT31)) {
      continue;
    }

    Valid++;
    // A group that matches some stream of UFS's 0x100-0x10f
    if (((Smr ^ UFS_STREAM) & 0x7FFF & ~((Smr >> 16) | UFS_MASK)) != 0) {
      continue;
    }

    S2cr = MmioRead32 (APPS_SMMU + 0xC00 + 4 * Index);
    Bank = S2cr & 0xFF;
    DEBUG ((
      DEBUG_ERROR,
      "S9LOG: smmu smr%ld %x s2cr %x cb%d cbar %x cba2r %x sctlr %x\n",
      Index,
      Smr,
      S2cr,
      Bank,
      MmioRead32 (APPS_SMMU + 0x1000 + 4 * Bank),
      MmioRead32 (APPS_SMMU + 0x1800 + 4 * Bank),
      MmioRead32 (APPS_SMMU + (Pages + Bank) * SIZE_4KB)
      ));
  }

  DEBUG ((DEBUG_ERROR, "S9LOG: smmu %ld of %ld stream groups valid\n", Valid, Groups));
}

STATIC
VOID
EFIAPI
OnExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  mStopped = TRUE;
}

//
// A reboot request from XNU (2026-11-28; Sdm845UfsProbe.cpp, rebootAsked; dev-ssh.sh --reboot menu|ENTRY). Eight copies of a
// 64-byte mailbox, one in each 32 KiB of ramoops' dmesg zone at +0x7B00 (bit 10 clear, so a reset keeps them, as once.sh's
// markers at +0x7BF0 next to them): magic "S9RB", kind (1: the menu, 2: an entry; 3, "ios", is only for once.sh's U-Boot
// script, which boots UEFI again while any copy has the magic, and is cleared here like the rest), the id's length, a checksum, the id.
// The first good copy wins and all eight are cleared. The request is one-shot: \EFI\UniXNU\unixnu.toml is saved as
// unixnu.toml.s9keep and gets the entry as its default with a 2 s timeout (the menu: 300 s); the next start with no request
// puts the saved file back.
//
#define RB_BASE    0xA1300000
#define RB_STRIDE  0x8000
#define RB_OFFSET  0x7B00
#define RB_COPIES  8
#define RB_MAGIC   0x42523953   // "S9RB"
#define RB_ID_MAX  48

typedef struct {
  UINT32  Magic;
  UINT32  Kind;
  UINT32  Len;
  UINT32  Sum;
  CHAR8   Id[RB_ID_MAX];
} REBOOT_BOX;

#define TOML_PATH  L"\\EFI\\UniXNU\\unixnu.toml"
#define KEEP_PATH  L"\\EFI\\UniXNU\\unixnu.toml.s9keep"
#define TOML_MAX   SIZE_512KB   // below 1000000, AsciiSPrint's limit (PcdMaximumAsciiStringLength). The menu was 165 KB by 2026-12-26; at 64 KB a one-shot reboot cut it short and lost its later entries
#define RUN_TOKEN_PATH  L"\\EFI\\UniXNU\\run.token"
#define RUN_SEEN_PATH   L"\\EFI\\UniXNU\\run.seen"

STATIC
BOOLEAN
RebootBoxRead (
  OUT REBOOT_BOX  *Box
  )
{
  BOOLEAN  Found = FALSE;

  for (UINTN Copy = 0; Copy < RB_COPIES; Copy++) {
    volatile REBOOT_BOX  *Slot = (volatile REBOOT_BOX *)(UINTN)(RB_BASE + Copy * RB_STRIDE + RB_OFFSET);
    if (!Found && (Slot->Magic == RB_MAGIC) && ((Slot->Kind == 1) || (Slot->Kind == 2)) && (Slot->Len < RB_ID_MAX)) {
      UINT32  Sum = Slot->Kind + Slot->Len;
      for (UINT32 Index = 0; Index < Slot->Len; Index++) {
        Sum += (UINT8)Slot->Id[Index];
      }
      if ((Sum ^ 0x5A5A5A5AU) == Slot->Sum) {
        Box->Magic = Slot->Magic;
        Box->Kind  = Slot->Kind;
        Box->Len   = Slot->Len;
        Box->Sum   = Slot->Sum;
        for (UINT32 Index = 0; Index < RB_ID_MAX; Index++) {
          Box->Id[Index] = (Index < Slot->Len) ? Slot->Id[Index] : '\0';
        }
        Found = TRUE;
      }
    }
    // Every copy goes, good or not, so a stale request can't come back
    for (UINTN Word = 0; Word < sizeof (REBOOT_BOX) / 4; Word++) {
      ((volatile UINT32 *)Slot)[Word] = 0;
    }
  }
  return Found;
}

//
// The same request in UFS (2026-11-28): a run ends with the watchdog's bite, a power-off reset that loses DRAM
// (m4-ios27-b-rb), so Sdm845UfsProbe.cpp (rebootPrepare) also writes the box to the last 4 KiB of GPT entry "misc" (1 MiB;
// Android uses only its block 8). That copy wins over DRAM's. Like those, it is cleared (the whole block zeroed) whether it
// was good or not; kind 3 ("ios") is only for U-Boot and isn't a request here.
//
STATIC
BOOLEAN
MiscBoxRead (
  OUT REBOOT_BOX  *Box
  )
{
  EFI_HANDLE  *Handles = NULL;
  UINTN       Count    = 0;
  BOOLEAN     Found    = FALSE;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiPartitionInfoProtocolGuid, NULL, &Count, &Handles))) {
    return FALSE;
  }
  for (UINTN Index = 0; Index < Count; Index++) {
    EFI_PARTITION_INFO_PROTOCOL  *Info;
    EFI_BLOCK_IO_PROTOCOL        *Bio;
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiPartitionInfoProtocolGuid, (VOID **)&Info)) ||
        (Info->Type != PARTITION_TYPE_GPT) || (StrCmp (Info->Info.Gpt.PartitionName, L"misc") != 0) ||
        EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiBlockIoProtocolGuid, (VOID **)&Bio)) ||
        (Bio->Media->BlockSize != 4096) || (Bio->Media->LastBlock != 255) || Bio->Media->ReadOnly)
    {
      continue;
    }
    UINT8  *Block = AllocateZeroPool (4096);
    if (Block == NULL) {
      break;
    }
    if (!EFI_ERROR (Bio->ReadBlocks (Bio, Bio->Media->MediaId, 255, 4096, Block))) {
      REBOOT_BOX  *Slot = (REBOOT_BOX *)Block;
      if ((Slot->Magic == RB_MAGIC) && ((Slot->Kind == 1) || (Slot->Kind == 2)) && (Slot->Len < RB_ID_MAX)) {
        UINT32  Sum = Slot->Kind + Slot->Len;
        for (UINT32 Byte = 0; Byte < Slot->Len; Byte++) {
          Sum += (UINT8)Slot->Id[Byte];
        }
        if ((Sum ^ 0x5A5A5A5AU) == Slot->Sum) {
          CopyMem (Box, Slot, sizeof (REBOOT_BOX));
          for (UINT32 Byte = Slot->Len; Byte < RB_ID_MAX; Byte++) {
            Box->Id[Byte] = '\0';
          }
          Found = TRUE;
        }
      }
      if (!IsZeroBuffer (Block, 4096)) {
        ZeroMem (Block, 4096);
        EFI_STATUS  Status = Bio->WriteBlocks (Bio, Bio->Media->MediaId, 255, 4096, Block);
        if (!EFI_ERROR (Status)) {
          Status = Bio->FlushBlocks (Bio);
        }
        DEBUG ((DEBUG_ERROR, "S9LOG: misc's request block (%a) cleared: %r\n", Found ? "a request" : "no request", Status));
      }
    }
    FreePool (Block);
    break;
  }
  FreePool (Handles);
  return Found;
}

STATIC
EFI_STATUS
FileRead (
  IN  EFI_FILE_PROTOCOL  *Root,
  IN  CHAR16             *Path,
  OUT CHAR8              *Buffer,
  OUT UINTN              *Size
  )
{
  EFI_FILE_PROTOCOL  *File;
  EFI_STATUS         Status = Root->Open (Root, &File, Path, EFI_FILE_MODE_READ, 0);

  if (EFI_ERROR (Status)) {
    return Status;
  }
  *Size  = TOML_MAX - 1;
  Status = File->Read (File, Size, Buffer);
  File->Close (File);
  if (!EFI_ERROR (Status)) {
    Buffer[*Size] = '\0';
    if (*Size == TOML_MAX - 1) {
      DEBUG ((DEBUG_ERROR, "S9LOG: %s is too large to edit\n", Path));
      Status = EFI_BUFFER_TOO_SMALL;   // never write back a file that was cut short
    }
  }
  return Status;
}

// Replaces the file: deleted first, so a shorter text leaves no tail
STATIC
EFI_STATUS
FileWrite (
  IN EFI_FILE_PROTOCOL  *Root,
  IN CHAR16             *Path,
  IN CONST CHAR8        *Buffer,
  IN UINTN              Size
  )
{
  EFI_FILE_PROTOCOL  *File;
  EFI_STATUS         Status = Root->Open (Root, &File, Path, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);

  if (!EFI_ERROR (Status)) {
    File->Delete (File);   // closes it
  }
  Status = Root->Open (Root, &File, Path, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  Status = File->Write (File, &Size, (VOID *)Buffer);
  File->Flush (File);
  File->Close (File);
  return Status;
}

STATIC
VOID
FileDelete (
  IN EFI_FILE_PROTOCOL  *Root,
  IN CHAR16             *Path
  )
{
  EFI_FILE_PROTOCOL  *File;

  if (!EFI_ERROR (Root->Open (Root, &File, Path, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0))) {
    File->Delete (File);
  }
}

// The toml with [boot]'s default and timeout lines replaced (Id NULL: the default stays)
STATIC
UINTN
TomlEdit (
  IN  CONST CHAR8  *In,
  OUT CHAR8        *Out,
  IN  CONST CHAR8  *Id,
  IN  UINTN        Timeout
  )
{
  UINTN    Used = 0;
  BOOLEAN  InBoot = FALSE;

  for (CONST CHAR8 *Line = In; *Line != '\0';) {
    CONST CHAR8  *End = Line;
    while ((*End != '\0') && (*End != '\n')) {
      End++;
    }
    UINTN  Len = (UINTN)(End - Line) + ((*End == '\n') ? 1 : 0);
    if (*Line == '[') {
      InBoot = (AsciiStrnCmp (Line, "[boot]", 6) == 0);
    }
    if (InBoot && (AsciiStrnCmp (Line, "timeout", 7) == 0)) {
      Used += AsciiSPrint (Out + Used, TOML_MAX - Used, "timeout = %u\n", (UINT32)Timeout);
    } else if (InBoot && (Id != NULL) && (AsciiStrnCmp (Line, "default", 7) == 0)) {
      Used += AsciiSPrint (Out + Used, TOML_MAX - Used, "default = \"%a\"\n", Id);
    } else if (Used + Len < TOML_MAX) {
      CopyMem (Out + Used, Line, Len);
      Used += Len;
    }
    Line += Len;
  }
  Out[Used] = '\0';
  return Used;
}

STATIC
VOID
RebootRequest (
  IN EFI_HANDLE  Device
  )
{
  REBOOT_BOX                       Box;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Root;
  CHAR8                            *Text, *Edited;
  UINTN                            Size;
  REBOOT_BOX                       Dram;
  BOOLEAN                          FromMisc = MiscBoxRead (&Box);
  BOOLEAN                          FromDram = RebootBoxRead (FromMisc ? &Dram : &Box);   // always read, so always cleared
  BOOLEAN                          Asked    = FromMisc || FromDram;

  if (EFI_ERROR (gBS->HandleProtocol (Device, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) ||
      EFI_ERROR (Fs->OpenVolume (Fs, &Root)))
  {
    if (Asked) {
      DEBUG ((DEBUG_ERROR, "S9LOG: reboot request (kind %u) but no file system to edit the menu on\n", Box.Kind));
    }
    return;
  }
  Text   = AllocatePool (TOML_MAX);
  Edited = AllocatePool (TOML_MAX);
  if ((Text == NULL) || (Edited == NULL)) {
    goto done;
  }
  //
  // The run token (2026-11-28, uefi-s9plus/once.sh): a run leaves its 4-byte magic as \EFI\UniXNU\run.token; this boot
  // copies it to run.seen, which once.sh's U-Boot script reads (fatload) on the next start. So the next start is Lineage's even
  // when the reset lost DRAM and once.sh's markers with it (m4-ios27-a-fast, -b-dbg: iOS booted again and again). A boot by
  // hand has no token and leaves run.seen alone; a stale run.seen holds an older run's magic, which no script matches.
  //
  if (!EFI_ERROR (FileRead (Root, RUN_TOKEN_PATH, Text, &Size)) && (Size == 4)) {
    EFI_STATUS  Status = FileWrite (Root, RUN_SEEN_PATH, Text, 4);
    if (!EFI_ERROR (Status)) {
      FileDelete (Root, RUN_TOKEN_PATH);
    }
    DEBUG ((DEBUG_ERROR, "S9LOG: run token %08x seen: %r\n", *(UINT32 *)Text, Status));
  }
  if (!Asked) {
    // One-shot: a request from the last boot left the menu's own file saved; put it back
    if (!EFI_ERROR (FileRead (Root, KEEP_PATH, Text, &Size))) {
      EFI_STATUS  Status = FileWrite (Root, TOML_PATH, Text, Size);
      if (!EFI_ERROR (Status)) {
        FileDelete (Root, KEEP_PATH);
      }
      DEBUG ((DEBUG_ERROR, "S9LOG: the menu's own unixnu.toml is back after a one-shot reboot: %r\n", Status));
    }
    goto done;
  }
  if (EFI_ERROR (FileRead (Root, KEEP_PATH, Text, &Size))) {
    // No saved copy yet: the file as it is now is the menu's own
    if (EFI_ERROR (FileRead (Root, TOML_PATH, Text, &Size)) || EFI_ERROR (FileWrite (Root, KEEP_PATH, Text, Size))) {
      DEBUG ((DEBUG_ERROR, "S9LOG: reboot request: can't save unixnu.toml; the menu stays as it is\n"));
      goto done;
    }
  }
  Size = TomlEdit (Text, Edited, (Box.Kind == 2) ? Box.Id : NULL, (Box.Kind == 2) ? 2 : 300);
  if ((AsciiStrStr (Edited, "\ntimeout = ") == NULL) || (AsciiStrStr (Edited, "\ndefault = ") == NULL)) {
    DEBUG ((DEBUG_ERROR, "S9LOG: reboot request: the edited menu lost its default; the menu stays as it is\n"));
    goto done;
  }
  DEBUG ((
    DEBUG_ERROR,
    "S9LOG: reboot request from XNU: %a%a, for this boot only: %r\n",
    (Box.Kind == 2) ? "entry " : "the menu (300 s)",
    (Box.Kind == 2) ? Box.Id : "",
    FileWrite (Root, TOML_PATH, Edited, Size)
    ));
done:
  if (Text != NULL) {
    FreePool (Text);
  }
  if (Edited != NULL) {
    FreePool (Edited);
  }
  Root->Close (Root);
}

EFI_STATUS
EFIAPI
S9LogMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS                 Status;
  EFI_LOADED_IMAGE_PROTOCOL  *Self;
  EFI_DEVICE_PATH_PROTOCOL   *Path;
  EFI_HANDLE                 SerialHandle;
  EFI_HANDLE                 Child;

  SerialHandle = NULL;
  Status       = gBS->InstallMultipleProtocolInterfaces (&SerialHandle, &gEfiSerialIoProtocolGuid, &mSerial, NULL);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "S9LOG: no Serial I/O: %r\n", Status));
  }

  gBS->CreateEventEx (
         EVT_NOTIFY_SIGNAL,
         TPL_CALLBACK,
         OnExitBootServices,
         NULL,
         &gEfiEventExitBootServicesGuid,
         &mExitBootServicesEvent
         );

  mOutputString                      = gST->ConOut->OutputString;
  gST->ConOut->OutputString          = TeeOutputString;
  if ((gST->StdErr != NULL) && (gST->StdErr != gST->ConOut)) {
    mErrOutputString                 = gST->StdErr->OutputString;
    gST->StdErr->OutputString        = TeeErrOutputString;
  }

  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Self);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  RebootRequest (Self->DeviceHandle);
  LogFreeRuns ();
  ReservePanicBuffer ();
  LogUfs ();
  Path = FileDevicePath (Self->DeviceHandle, L"\\EFI\\UniXNU\\UniXNU.efi");
  DEBUG ((DEBUG_ERROR, "S9LOG: starting \\EFI\\UniXNU\\UniXNU.efi\n"));
  Status = gBS->LoadImage (FALSE, ImageHandle, Path, NULL, 0, &Child);
  if (!EFI_ERROR (Status)) {
    Status = gBS->StartImage (Child, NULL, NULL);
  }

  Flush (&mSerialLine);
  Flush (&mConLine);
  DEBUG ((DEBUG_ERROR, "S9LOG: UniXNU returned: %r\n", Status));
  return Status;
}
