/** @file
  A Graphics Output view of a real GOP, scaled down by a whole number, for
  the text console only.
**/

#ifndef SCALED_GOP_H_
#define SCALED_GOP_H_

#include <Protocol/GraphicsOutput.h>

/**
  Wrap a GOP in a view whose pixels are Scale x Scale blocks of the real one.

  @param[in] Real  The real GOP.

  @return The scaled view, or Real itself if no scale above 1 fits or memory
          runs out.
**/
EFI_GRAPHICS_OUTPUT_PROTOCOL *
ScaledGopWrap (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL  *Real
  );

#endif
