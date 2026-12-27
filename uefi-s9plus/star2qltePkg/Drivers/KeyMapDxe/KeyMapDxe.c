/** @file
  KeyMapDxe: the S9+'s side keys as menu keys.

  Qualcomm's ButtonsDxe sends Volume Up and Down as the Up and Down arrows,
  which menus already use, but Power as SCAN_VOLUME_UP (0x80) and Bixby as
  scan code 0x40, which nothing treats as select or back. This driver wraps
  ReadKeyStroke and ReadKeyStrokeEx of every Simple Text Input instance (the
  buttons' and the console splitter's; translating twice is harmless) and
  turns Power into Enter and Bixby into Escape. Other keys pass unchanged.
**/

#include <Uefi.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/SimpleTextInEx.h>

#define POWER_SCAN  SCAN_VOLUME_UP
#define BIXBY_SCAN  0x0040
#define MAX_INPUTS  16

typedef struct {
  EFI_SIMPLE_TEXT_INPUT_PROTOCOL    *This;
  EFI_INPUT_READ_KEY                Read;
} TEXT_IN;

typedef struct {
  EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL    *This;
  EFI_INPUT_READ_KEY_EX                Read;
} TEXT_IN_EX;

STATIC TEXT_IN     mTextIn[MAX_INPUTS];
STATIC UINTN       mTextInCount;
STATIC TEXT_IN_EX  mTextInEx[MAX_INPUTS];
STATIC UINTN       mTextInExCount;
STATIC VOID        *mTextInRegistration;
STATIC VOID        *mTextInExRegistration;

STATIC
VOID
MapKey (
  IN OUT EFI_INPUT_KEY  *Key
  )
{
  if (Key->UnicodeChar != CHAR_NULL) {
    return;
  }

  if (Key->ScanCode == POWER_SCAN) {
    Key->ScanCode    = SCAN_NULL;
    Key->UnicodeChar = CHAR_CARRIAGE_RETURN;
  } else if (Key->ScanCode == BIXBY_SCAN) {
    Key->ScanCode = SCAN_ESC;
  }
}

STATIC
EFI_STATUS
EFIAPI
MappedReadKeyStroke (
  IN  EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  OUT EFI_INPUT_KEY                   *Key
  )
{
  EFI_STATUS  Status;
  UINTN       Index;

  for (Index = 0; Index < mTextInCount; Index++) {
    if (mTextIn[Index].This == This) {
      Status = mTextIn[Index].Read (This, Key);
      if (!EFI_ERROR (Status)) {
        MapKey (Key);
      }

      return Status;
    }
  }

  return EFI_DEVICE_ERROR;
}

STATIC
EFI_STATUS
EFIAPI
MappedReadKeyStrokeEx (
  IN  EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  OUT EFI_KEY_DATA                       *KeyData
  )
{
  EFI_STATUS  Status;
  UINTN       Index;

  for (Index = 0; Index < mTextInExCount; Index++) {
    if (mTextInEx[Index].This == This) {
      Status = mTextInEx[Index].Read (This, KeyData);
      if (!EFI_ERROR (Status)) {
        MapKey (&KeyData->Key);
      }

      return Status;
    }
  }

  return EFI_DEVICE_ERROR;
}

// Wrap every Simple Text Input instance not wrapped yet
STATIC
VOID
EFIAPI
WrapTextIn (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_HANDLE                      *Handles;
  UINTN                           HandleCount;
  UINTN                           Index;
  UINTN                           Known;
  EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *TextIn;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleTextInProtocolGuid, NULL, &HandleCount, &Handles))) {
    return;
  }

  for (Index = 0; Index < HandleCount; Index++) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleTextInProtocolGuid, (VOID **)&TextIn)) ||
        (TextIn->ReadKeyStroke == MappedReadKeyStroke) || (mTextInCount == MAX_INPUTS))
    {
      continue;
    }

    for (Known = 0; Known < mTextInCount && mTextIn[Known].This != TextIn; Known++) {
    }

    if (Known == mTextInCount) {
      mTextIn[mTextInCount].This = TextIn;
      mTextIn[mTextInCount].Read = TextIn->ReadKeyStroke;
      mTextInCount++;
      TextIn->ReadKeyStroke = MappedReadKeyStroke;
    }
  }

  gBS->FreePool (Handles);
}

// Wrap every Simple Text Input Ex instance not wrapped yet
STATIC
VOID
EFIAPI
WrapTextInEx (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_HANDLE                         *Handles;
  UINTN                              HandleCount;
  UINTN                              Index;
  UINTN                              Known;
  EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *TextInEx;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleTextInputExProtocolGuid, NULL, &HandleCount, &Handles))) {
    return;
  }

  for (Index = 0; Index < HandleCount; Index++) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleTextInputExProtocolGuid, (VOID **)&TextInEx)) ||
        (TextInEx->ReadKeyStrokeEx == MappedReadKeyStrokeEx) || (mTextInExCount == MAX_INPUTS))
    {
      continue;
    }

    for (Known = 0; Known < mTextInExCount && mTextInEx[Known].This != TextInEx; Known++) {
    }

    if (Known == mTextInExCount) {
      mTextInEx[mTextInExCount].This = TextInEx;
      mTextInEx[mTextInExCount].Read = TextInEx->ReadKeyStrokeEx;
      mTextInExCount++;
      TextInEx->ReadKeyStrokeEx = MappedReadKeyStrokeEx;
    }
  }

  gBS->FreePool (Handles);
}

EFI_STATUS
EFIAPI
KeyMapDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_EVENT  Event;

  // Each callback also runs once now, for the instances already installed
  Event = EfiCreateProtocolNotifyEvent (&gEfiSimpleTextInProtocolGuid, TPL_CALLBACK, WrapTextIn, NULL, &mTextInRegistration);
  ASSERT (Event != NULL);
  Event = EfiCreateProtocolNotifyEvent (&gEfiSimpleTextInputExProtocolGuid, TPL_CALLBACK, WrapTextInEx, NULL, &mTextInExRegistration);
  ASSERT (Event != NULL);
  return EFI_SUCCESS;
}
