// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef DARWIN_BOOT_VIDEO_H_
#define DARWIN_BOOT_VIDEO_H_

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Protocol/GraphicsOutput.h>

STATIC
EFI_STATUS
DarwinBootVideoFromGop (CONST EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINT64 Video[6])
{
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;
  UINT64 RowBytes;
  UINT64 Bytes;
  UINT32 BytesPerPixel;

  ZeroMem (Video, 6 * sizeof (*Video));
  if ((Gop->Mode == NULL) || (Gop->Mode->Info == NULL) ||
      (Gop->Mode->SizeOfInfo < sizeof (*Info))) { return EFI_COMPROMISED_DATA; }
  Info = Gop->Mode->Info;
  if (Info->PixelFormat == PixelBlueGreenRedReserved8BitPerColor) {
    BytesPerPixel = 4;
    Video[5] = 32;
  } else if ((Info->PixelFormat == PixelBitMask) &&
             (Info->PixelInformation.RedMask == 0x00FF0000) &&
             (Info->PixelInformation.GreenMask == 0x0000FF00) &&
             (Info->PixelInformation.BlueMask == 0x000000FF) &&
             (Info->PixelInformation.ReservedMask == 0)) {
    BytesPerPixel = 3;
    Video[5] = 24;
  } else {
    return EFI_UNSUPPORTED;
  }
  RowBytes = (UINT64)Info->PixelsPerScanLine * BytesPerPixel;
  if ((Info->HorizontalResolution == 0) || (Info->VerticalResolution == 0) ||
      (Info->PixelsPerScanLine < Info->HorizontalResolution) ||
      (Info->VerticalResolution > MAX_UINT64 / RowBytes)) { return EFI_COMPROMISED_DATA; }
  Bytes = RowBytes * Info->VerticalResolution;
  if ((Gop->Mode->FrameBufferBase == 0) ||
      ((BytesPerPixel == 4) && (Gop->Mode->FrameBufferBase & 3)) ||
      (Gop->Mode->FrameBufferSize < Bytes) ||
      (Gop->Mode->FrameBufferBase > MAX_UINT64 - Gop->Mode->FrameBufferSize)) { return EFI_COMPROMISED_DATA; }
  Video[0] = Gop->Mode->FrameBufferBase;
  /* v_display=0 selects the XNU text video console; the hand-off band still uses Video[0]. */
  Video[1] = 0;
  Video[2] = RowBytes;
  Video[3] = Info->HorizontalResolution;
  Video[4] = Info->VerticalResolution;
  return EFI_SUCCESS;
}

#endif
