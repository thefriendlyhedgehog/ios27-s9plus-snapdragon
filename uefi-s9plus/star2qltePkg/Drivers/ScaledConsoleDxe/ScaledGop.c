/** @file
  ScaledGop: a scaled-down view of a GOP for the text console.

  GraphicsConsoleDxe draws 8x19 glyphs one to one, which on the S9+'s
  1440x2960 panel makes text about 0.4 mm wide. The console here draws on
  this view instead: every pixel it draws becomes a Scale x Scale block on
  the real screen. Scale is the largest whole number that still leaves the
  view 640 pixels wide, the 80 columns UEFI requires (2 on the S9+: 720x1480,
  90x77 characters). The view is Blt-only, so nothing writes its frame
  buffer directly; the real GOP, with its native mode, is what the logo and
  the OS see.
**/

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include "ScaledGop.h"

#define MIN_VIEW_WIDTH  640   // 80 columns of 8-pixel glyphs

typedef struct {
  EFI_GRAPHICS_OUTPUT_PROTOCOL            Gop;    // first, so This casts back
  EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE       Mode;
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION    Info;
  EFI_GRAPHICS_OUTPUT_PROTOCOL            *Real;
  UINTN                                   Scale;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL           *Line;  // Scale rows of the real screen
  UINTN                                   LinePixels;
} SCALED_GOP;

STATIC
UINTN
ScaleFor (
  IN UINT32  HorizontalResolution
  )
{
  UINTN  Scale;

  Scale = HorizontalResolution / MIN_VIEW_WIDTH;
  return (Scale == 0) ? 1 : Scale;
}

// The real mode's information, scaled down and Blt-only
STATIC
VOID
ScaleInfo (
  IN  CONST EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  *Real,
  IN  UINTN                                       Scale,
  OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION        *Info
  )
{
  CopyMem (Info, Real, sizeof (*Info));
  Info->HorizontalResolution = (UINT32)(Real->HorizontalResolution / Scale);
  Info->VerticalResolution   = (UINT32)(Real->VerticalResolution / Scale);
  Info->PixelsPerScanLine    = Info->HorizontalResolution;
  Info->PixelFormat          = PixelBltOnly;
  ZeroMem (&Info->PixelInformation, sizeof (Info->PixelInformation));
}

// Follow the real GOP's current mode
STATIC
VOID
SyncMode (
  IN OUT SCALED_GOP  *Scaled
  )
{
  Scaled->Scale = ScaleFor (Scaled->Real->Mode->Info->HorizontalResolution);
  ScaleInfo (Scaled->Real->Mode->Info, Scaled->Scale, &Scaled->Info);
  Scaled->Mode.MaxMode         = Scaled->Real->Mode->MaxMode;
  Scaled->Mode.Mode            = Scaled->Real->Mode->Mode;
  Scaled->Mode.Info            = &Scaled->Info;
  Scaled->Mode.SizeOfInfo      = sizeof (Scaled->Info);
  Scaled->Mode.FrameBufferBase = 0;
  Scaled->Mode.FrameBufferSize = 0;
}

// A buffer of at least Pixels pixels, kept between calls
STATIC
EFI_GRAPHICS_OUTPUT_BLT_PIXEL *
LineBuffer (
  IN OUT SCALED_GOP  *Scaled,
  IN     UINTN       Pixels
  )
{
  if (Pixels > Scaled->LinePixels) {
    if (Scaled->Line != NULL) {
      FreePool (Scaled->Line);
    }

    Scaled->Line       = AllocatePool (Pixels * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
    Scaled->LinePixels = (Scaled->Line == NULL) ? 0 : Pixels;
  }

  return Scaled->Line;
}

STATIC
EFI_STATUS
EFIAPI
ScaledQueryMode (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL          *This,
  IN  UINT32                                ModeNumber,
  OUT UINTN                                 *SizeOfInfo,
  OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  **Info
  )
{
  SCALED_GOP                            *Scaled;
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  *RealInfo;
  UINTN                                 RealSize;
  EFI_STATUS                            Status;

  Scaled = (SCALED_GOP *)This;
  Status = Scaled->Real->QueryMode (Scaled->Real, ModeNumber, &RealSize, &RealInfo);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  *Info = AllocatePool (sizeof (**Info));
  if (*Info == NULL) {
    FreePool (RealInfo);
    return EFI_OUT_OF_RESOURCES;
  }

  ScaleInfo (RealInfo, ScaleFor (RealInfo->HorizontalResolution), *Info);
  *SizeOfInfo = sizeof (**Info);
  FreePool (RealInfo);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
ScaledSetMode (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL  *This,
  IN UINT32                        ModeNumber
  )
{
  SCALED_GOP  *Scaled;
  EFI_STATUS  Status;

  Scaled = (SCALED_GOP *)This;
  Status = Scaled->Real->SetMode (Scaled->Real, ModeNumber);
  SyncMode (Scaled);
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
ScaledBlt (
  IN     EFI_GRAPHICS_OUTPUT_PROTOCOL       *This,
  IN OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL      *BltBuffer OPTIONAL,
  IN     EFI_GRAPHICS_OUTPUT_BLT_OPERATION  BltOperation,
  IN     UINTN                              SourceX,
  IN     UINTN                              SourceY,
  IN     UINTN                              DestinationX,
  IN     UINTN                              DestinationY,
  IN     UINTN                              Width,
  IN     UINTN                              Height,
  IN     UINTN                              Delta OPTIONAL
  )
{
  SCALED_GOP                     *Scaled;
  EFI_GRAPHICS_OUTPUT_PROTOCOL   *Real;
  UINTN                          S;
  UINTN                          X;
  UINTN                          Y;
  UINTN                          Index;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Line;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Row;
  EFI_STATUS                     Status;

  Scaled = (SCALED_GOP *)This;
  Real   = Scaled->Real;
  S      = Scaled->Scale;

  if ((Width == 0) || (Height == 0) || ((UINTN)BltOperation >= EfiGraphicsOutputBltOperationMax)) {
    return EFI_INVALID_PARAMETER;
  }

  if (Delta == 0) {
    Delta = Width * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL);
  }

  switch (BltOperation) {
    case EfiBltVideoFill:
      return Real->Blt (Real, BltBuffer, EfiBltVideoFill, 0, 0, DestinationX * S, DestinationY * S, Width * S, Height * S, 0);

    case EfiBltVideoToVideo:
      return Real->Blt (Real, NULL, EfiBltVideoToVideo, SourceX * S, SourceY * S, DestinationX * S, DestinationY * S, Width * S, Height * S, 0);

    case EfiBltBufferToVideo:
      // One row of the buffer at a time, widened, then drawn S rows tall
      Line = LineBuffer (Scaled, Width * S * S);
      if ((Line == NULL) || (BltBuffer == NULL)) {
        return EFI_OUT_OF_RESOURCES;
      }

      for (Y = 0; Y < Height; Y++) {
        Row = (EFI_GRAPHICS_OUTPUT_BLT_PIXEL *)((UINT8 *)BltBuffer + (SourceY + Y) * Delta) + SourceX;
        for (X = 0; X < Width; X++) {
          for (Index = 0; Index < S; Index++) {
            Line[X * S + Index] = Row[X];
          }
        }

        for (Index = 1; Index < S; Index++) {
          CopyMem (Line + Index * Width * S, Line, Width * S * sizeof (*Line));
        }

        Status = Real->Blt (Real, Line, EfiBltBufferToVideo, 0, 0, DestinationX * S, (DestinationY + Y) * S, Width * S, S, 0);
        if (EFI_ERROR (Status)) {
          return Status;
        }
      }

      return EFI_SUCCESS;

    case EfiBltVideoToBltBuffer:
      // Read each row's first real row and keep every S-th pixel
      Line = LineBuffer (Scaled, Width * S);
      if ((Line == NULL) || (BltBuffer == NULL)) {
        return EFI_OUT_OF_RESOURCES;
      }

      for (Y = 0; Y < Height; Y++) {
        Status = Real->Blt (Real, Line, EfiBltVideoToBltBuffer, SourceX * S, (SourceY + Y) * S, 0, 0, Width * S, 1, 0);
        if (EFI_ERROR (Status)) {
          return Status;
        }

        Row = (EFI_GRAPHICS_OUTPUT_BLT_PIXEL *)((UINT8 *)BltBuffer + (DestinationY + Y) * Delta) + DestinationX;
        for (X = 0; X < Width; X++) {
          Row[X] = Line[X * S];
        }
      }

      return EFI_SUCCESS;

    default:
      return EFI_INVALID_PARAMETER;
  }
}

EFI_GRAPHICS_OUTPUT_PROTOCOL *
ScaledGopWrap (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL  *Real
  )
{
  SCALED_GOP  *Scaled;

  if ((Real == NULL) || (Real->Mode == NULL) || (Real->Mode->Info == NULL) ||
      (ScaleFor (Real->Mode->Info->HorizontalResolution) == 1))
  {
    return Real;
  }

  // Never freed: the console isn't stopped on this device
  Scaled = AllocateZeroPool (sizeof (*Scaled));
  if (Scaled == NULL) {
    return Real;
  }

  Scaled->Real          = Real;
  Scaled->Gop.QueryMode = ScaledQueryMode;
  Scaled->Gop.SetMode   = ScaledSetMode;
  Scaled->Gop.Blt       = ScaledBlt;
  Scaled->Gop.Mode      = &Scaled->Mode;
  SyncMode (Scaled);
  return &Scaled->Gop;
}
