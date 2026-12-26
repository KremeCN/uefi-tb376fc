/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiDxe.h>
#include <Protocol/DevicePath.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/SimpleTextOut.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include "SafeDisplay.h"

#ifndef TB376FC_GOP_WINDOW_BASE
#define TB376FC_GOP_WINDOW_BASE  ((volatile UINT8 *)(UINTN)TB376FC_SAFE_FB_BASE)
#endif

#define TB376FC_TEXT_SCALE     4U
#define TB376FC_TEXT_CELL_W    (TB376FC_FONT_WIDTH * TB376FC_TEXT_SCALE)     /* 32 px */
#define TB376FC_TEXT_CELL_H    (TB376FC_FONT_CELL_ROWS * TB376FC_TEXT_SCALE) /* 40 px */
#define TB376FC_TEXT_MARGIN_X  32U
#define TB376FC_TEXT_MARGIN_Y  24U
#define TB376FC_TEXT_COLS      ((TB376FC_SAFE_FB_WIDTH - 64U) / TB376FC_TEXT_CELL_W)  /* 107 */
#define TB376FC_TEXT_ROWS      ((TB376FC_SAFE_FB_HEIGHT - 48U) / TB376FC_TEXT_CELL_H) /* 38 */

STATIC_ASSERT (TB376FC_TEXT_COLS == 107U, "Expected 107 console columns");
STATIC_ASSERT (TB376FC_TEXT_ROWS == 38U, "Expected 38 console rows");

#pragma pack(1)
typedef struct {
  VENDOR_DEVICE_PATH          Vendor;
  EFI_DEVICE_PATH_PROTOCOL    End;
} TB376FC_GOP_DEVICE_PATH;
#pragma pack()

STATIC_ASSERT (sizeof (TB376FC_GOP_DEVICE_PATH) == 24U, "Unexpected GOP device path size");

volatile UINT8  *mGopWindow = TB376FC_GOP_WINDOW_BASE;

STATIC CONST UINT32  mTb376fcEfiPalette[16] = {
  0x000000U, /* 0x0 EFI_BLACK */
  0x0000AAU, /* 0x1 EFI_BLUE */
  0x00AA00U, /* 0x2 EFI_GREEN */
  0x00AAAAU, /* 0x3 EFI_CYAN */
  0xAA0000U, /* 0x4 EFI_RED */
  0xAA00AAU, /* 0x5 EFI_MAGENTA */
  0xAA5500U, /* 0x6 EFI_BROWN */
  0xCCCCCCU, /* 0x7 EFI_LIGHTGRAY */
  0x555555U, /* 0x8 EFI_DARKGRAY */
  0x5555FFU, /* 0x9 EFI_LIGHTBLUE */
  0x55FF55U, /* 0xA EFI_LIGHTGREEN */
  0x55FFFFU, /* 0xB EFI_LIGHTCYAN */
  0xFF5555U, /* 0xC EFI_LIGHTRED */
  0xFF55FFU, /* 0xD EFI_LIGHTMAGENTA */
  0xFFFF55U, /* 0xE EFI_YELLOW */
  0xFFFFFFU  /* 0xF EFI_WHITE */
};

STATIC TB376FC_GOP_DEVICE_PATH  mGopDevicePath = {
  {
    {
      HARDWARE_DEVICE_PATH,
      HW_VENDOR_DP,
      {
        (UINT8)(sizeof (VENDOR_DEVICE_PATH)),
        (UINT8)(sizeof (VENDOR_DEVICE_PATH) >> 8)
      }
    },
    { 0x067f391a, 0x82e5, 0x4cb6, { 0xa9, 0x72, 0x37, 0x6f, 0xc0, 0x01, 0x00, 0x10 } }
  },
  {
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    {
      (UINT8)(sizeof (EFI_DEVICE_PATH_PROTOCOL)),
      (UINT8)(sizeof (EFI_DEVICE_PATH_PROTOCOL) >> 8)
    }
  }
};

STATIC EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  mGopModeInfo = {
  0U,
  TB376FC_SAFE_FB_WIDTH,
  TB376FC_SAFE_FB_HEIGHT,
  PixelBlueGreenRedReserved8BitPerColor,
  { 0U, 0U, 0U, 0U },
  TB376FC_SAFE_FB_WIDTH
};

STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE  mGopMode = {
  1U,
  0U,
  &mGopModeInfo,
  sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION),
  (EFI_PHYSICAL_ADDRESS)TB376FC_SAFE_FB_BASE,
  (UINTN)TB376FC_SAFE_FB_BYTES
};

STATIC EFI_SIMPLE_TEXT_OUTPUT_MODE  mTextOutMode = {
  1,
  0,
  (INT32)EFI_TEXT_ATTR (EFI_LIGHTGRAY, EFI_BLACK),
  0,
  0,
  FALSE
};

STATIC inline VOID
Tb376fcDisplayBarrier (
  VOID
  )
{
  #if defined (MDE_CPU_AARCH64) || defined (__aarch64__)
  __asm__ volatile ("dsb sy" ::: "memory");
  #endif
}

STATIC BOOLEAN
GopCheckScreenCoord (
  IN UINTN  X,
  IN UINTN  Y,
  IN UINTN  Width,
  IN UINTN  Height
  )
{
  if (X >= (UINTN)TB376FC_SAFE_FB_WIDTH || Y >= (UINTN)TB376FC_SAFE_FB_HEIGHT) {
    return FALSE;
  }

  if (Width > (UINTN)TB376FC_SAFE_FB_WIDTH - X) {
    return FALSE;
  }

  if (Height > (UINTN)TB376FC_SAFE_FB_HEIGHT - Y) {
    return FALSE;
  }

  return TRUE;
}

STATIC BOOLEAN
GopComputeBufferStride (
  IN  UINTN  BufX,
  IN  UINTN  BufY,
  IN  UINTN  Width,
  IN  UINTN  Height,
  IN  UINTN  Delta,
  OUT UINTN  *OutStride
  )
{
  UINTN  MaxPixels;
  UINTN  MinRowBytes;
  UINTN  Stride;
  UINTN  LastRow;

  MaxPixels = (~(UINTN)0U) / sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL);
  if (Width > MaxPixels || BufX > MaxPixels - Width) {
    return FALSE;
  }

  MinRowBytes = (BufX + Width) * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL);
  Stride      = (Delta == 0U) ? (Width * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL)) : Delta;
  if (Stride < MinRowBytes) {
    return FALSE;
  }

  if (Height > 0U) {
    if (BufY > (~(UINTN)0U) - (Height - 1U)) {
      return FALSE;
    }

    LastRow = BufY + (Height - 1U);
    if (Stride > 0U && LastRow > ((~(UINTN)0U) - MinRowBytes) / Stride) {
      return FALSE;
    }
  }

  *OutStride = Stride;
  return TRUE;
}

STATIC
EFI_STATUS
EFIAPI
GopQueryMode (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL          *This,
  IN  UINT32                                ModeNumber,
  OUT UINTN                                 *SizeOfInfo,
  OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  **Info
  )
{
  if (This == NULL || SizeOfInfo == NULL || Info == NULL || ModeNumber != 0U) {
    return EFI_INVALID_PARAMETER;
  }

  *Info = AllocateCopyPool (sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION), &mGopModeInfo);
  if (*Info == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  *SizeOfInfo = sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
GopSetMode (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL  *This,
  IN UINT32                        ModeNumber
  )
{
  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (ModeNumber != 0U) {
    return EFI_UNSUPPORTED;
  }

  if (mGopWindow == NULL) {
    return EFI_DEVICE_ERROR;
  }

  mGopMode.Mode            = 0U;
  mGopMode.FrameBufferBase = (EFI_PHYSICAL_ADDRESS)(UINTN)mGopWindow;

  Tb376fcSafeFillRect (mGopWindow, 0U, 0U, TB376FC_SAFE_FB_WIDTH, TB376FC_SAFE_FB_HEIGHT, 0x000000U);
  Tb376fcDisplayBarrier ();

  mTextOutMode.CursorColumn = 0;
  mTextOutMode.CursorRow    = 0;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
GopBlt (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL       *This,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL      *BltBuffer OPTIONAL,
  IN EFI_GRAPHICS_OUTPUT_BLT_OPERATION  BltOperation,
  IN UINTN                              SourceX,
  IN UINTN                              SourceY,
  IN UINTN                              DestinationX,
  IN UINTN                              DestinationY,
  IN UINTN                              Width,
  IN UINTN                              Height,
  IN UINTN                              Delta OPTIONAL
  )
{
  UINTN  RowStride;
  UINTN  Row;
  UINTN  Col;

  if (This == NULL || mGopWindow == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if ((UINT32)BltOperation >= (UINT32)EfiGraphicsOutputBltOperationMax) {
    return EFI_INVALID_PARAMETER;
  }

  switch (BltOperation) {
    case EfiBltVideoFill:
      if (BltBuffer == NULL || !GopCheckScreenCoord (DestinationX, DestinationY, Width, Height)) {
        return EFI_INVALID_PARAMETER;
      }

      if (Width == 0U || Height == 0U) {
        return EFI_SUCCESS;
      }

      for (Row = 0U; Row < Height; Row++) {
        UINTN  DstRowOff = (DestinationY + Row) * (UINTN)TB376FC_SAFE_FB_STRIDE + DestinationX * 4U;
        for (Col = 0U; Col < Width; Col++) {
          UINTN  DstOff = DstRowOff + Col * 4U;
          mGopWindow[DstOff + 0U] = BltBuffer[0].Blue;
          mGopWindow[DstOff + 1U] = BltBuffer[0].Green;
          mGopWindow[DstOff + 2U] = BltBuffer[0].Red;
        }
      }

      Tb376fcDisplayBarrier ();
      return EFI_SUCCESS;

    case EfiBltVideoToBltBuffer:
      if (BltBuffer == NULL || !GopCheckScreenCoord (SourceX, SourceY, Width, Height)) {
        return EFI_INVALID_PARAMETER;
      }

      if (Width == 0U || Height == 0U) {
        return EFI_SUCCESS;
      }

      if (!GopComputeBufferStride (DestinationX, DestinationY, Width, Height, Delta, &RowStride)) {
        return EFI_INVALID_PARAMETER;
      }

      for (Row = 0U; Row < Height; Row++) {
        UINTN  SrcRowOff = (SourceY + Row) * (UINTN)TB376FC_SAFE_FB_STRIDE + SourceX * 4U;
        UINT8  *DstRow   = (UINT8 *)BltBuffer + (DestinationY + Row) * RowStride + DestinationX * 4U;
        for (Col = 0U; Col < Width; Col++) {
          UINTN  SrcOff = SrcRowOff + Col * 4U;
          UINT8  *DstPx = DstRow + Col * 4U;
          DstPx[0] = mGopWindow[SrcOff + 0U];
          DstPx[1] = mGopWindow[SrcOff + 1U];
          DstPx[2] = mGopWindow[SrcOff + 2U];
          DstPx[3] = 0U;
        }
      }

      return EFI_SUCCESS;

    case EfiBltBufferToVideo:
      if (BltBuffer == NULL || !GopCheckScreenCoord (DestinationX, DestinationY, Width, Height)) {
        return EFI_INVALID_PARAMETER;
      }

      if (Width == 0U || Height == 0U) {
        return EFI_SUCCESS;
      }

      if (!GopComputeBufferStride (SourceX, SourceY, Width, Height, Delta, &RowStride)) {
        return EFI_INVALID_PARAMETER;
      }

      for (Row = 0U; Row < Height; Row++) {
        CONST UINT8  *SrcRow   = (CONST UINT8 *)BltBuffer + (SourceY + Row) * RowStride + SourceX * 4U;
        UINTN        DstRowOff = (DestinationY + Row) * (UINTN)TB376FC_SAFE_FB_STRIDE + DestinationX * 4U;
        for (Col = 0U; Col < Width; Col++) {
          CONST UINT8  *SrcPx = SrcRow + Col * 4U;
          UINTN        DstOff = DstRowOff + Col * 4U;
          mGopWindow[DstOff + 0U] = SrcPx[0];
          mGopWindow[DstOff + 1U] = SrcPx[1];
          mGopWindow[DstOff + 2U] = SrcPx[2];
        }
      }

      Tb376fcDisplayBarrier ();
      return EFI_SUCCESS;

    case EfiBltVideoToVideo:
      if (!GopCheckScreenCoord (SourceX, SourceY, Width, Height) ||
          !GopCheckScreenCoord (DestinationX, DestinationY, Width, Height))
      {
        return EFI_INVALID_PARAMETER;
      }

      if (Width == 0U || Height == 0U || (SourceX == DestinationX && SourceY == DestinationY)) {
        return EFI_SUCCESS;
      }

      for (Row = 0U; Row < Height; Row++) {
        UINTN  RowIdx    = (SourceY < DestinationY) ? (Height - 1U - Row) : Row;
        UINTN  SrcRowOff = (SourceY + RowIdx) * (UINTN)TB376FC_SAFE_FB_STRIDE + SourceX * 4U;
        UINTN  DstRowOff = (DestinationY + RowIdx) * (UINTN)TB376FC_SAFE_FB_STRIDE + DestinationX * 4U;
        for (Col = 0U; Col < Width; Col++) {
          UINTN  ColIdx = (SourceX < DestinationX) ? (Width - 1U - Col) : Col;
          UINTN  SrcOff = SrcRowOff + ColIdx * 4U;
          UINTN  DstOff = DstRowOff + ColIdx * 4U;
          UINT8  Blue   = mGopWindow[SrcOff + 0U];
          UINT8  Green  = mGopWindow[SrcOff + 1U];
          UINT8  Red    = mGopWindow[SrcOff + 2U];
          mGopWindow[DstOff + 0U] = Blue;
          mGopWindow[DstOff + 1U] = Green;
          mGopWindow[DstOff + 2U] = Red;
        }
      }

      Tb376fcDisplayBarrier ();
      return EFI_SUCCESS;

    default:
      return EFI_INVALID_PARAMETER;
  }
}

STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL  mGop = {
  GopQueryMode,
  GopSetMode,
  GopBlt,
  &mGopMode
};

STATIC VOID
TextGetColors (
  OUT UINT32  *FgRgb,
  OUT UINT32  *BgRgb
  )
{
  UINT32  Attr = (UINT32)mTextOutMode.Attribute;

  *FgRgb = mTb376fcEfiPalette[Attr & 0x0FU];
  *BgRgb = mTb376fcEfiPalette[(Attr >> 4) & 0x07U];
}

STATIC VOID
TextClearRow (
  IN UINT32  Row,
  IN UINT32  BgRgb
  )
{
  if (Row < TB376FC_TEXT_ROWS && mGopWindow != NULL) {
    UINT32  RowY = TB376FC_TEXT_MARGIN_Y + Row * TB376FC_TEXT_CELL_H;
    Tb376fcSafeFillRect (mGopWindow, 0U, RowY, TB376FC_SAFE_FB_WIDTH, TB376FC_TEXT_CELL_H, BgRgb);
  }
}

STATIC VOID
TextAdvanceRow (
  IN UINT32  BgRgb
  )
{
  mTextOutMode.CursorRow++;
  if ((UINT32)mTextOutMode.CursorRow >= TB376FC_TEXT_ROWS) {
    mTextOutMode.CursorRow = 0;
  }

  TextClearRow ((UINT32)mTextOutMode.CursorRow, BgRgb);
}

STATIC
EFI_STATUS
EFIAPI
TextClearScreen (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This
  )
{
  UINT32  FgRgb;
  UINT32  BgRgb;

  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (mGopWindow == NULL) {
    return EFI_DEVICE_ERROR;
  }

  TextGetColors (&FgRgb, &BgRgb);
  (VOID)FgRgb;
  Tb376fcSafeFillRect (mGopWindow, 0U, 0U, TB376FC_SAFE_FB_WIDTH, TB376FC_SAFE_FB_HEIGHT, BgRgb);
  Tb376fcDisplayBarrier ();

  mTextOutMode.CursorColumn = 0;
  mTextOutMode.CursorRow    = 0;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
TextReset (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN BOOLEAN                          ExtendedVerification
  )
{
  (VOID)ExtendedVerification;
  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  mTextOutMode.Mode          = 0;
  mTextOutMode.Attribute     = (INT32)EFI_TEXT_ATTR (EFI_LIGHTGRAY, EFI_BLACK);
  mTextOutMode.CursorVisible = FALSE;
  return TextClearScreen (This);
}

STATIC
EFI_STATUS
EFIAPI
TextOutputString (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN CHAR16                           *String
  )
{
  UINT32      FgRgb;
  UINT32      BgRgb;
  EFI_STATUS  Status;

  if (This == NULL || String == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (mGopWindow == NULL) {
    return EFI_DEVICE_ERROR;
  }

  if (mTextOutMode.CursorColumn < 0 || (UINT32)mTextOutMode.CursorColumn >= TB376FC_TEXT_COLS) {
    mTextOutMode.CursorColumn = 0;
  }

  if (mTextOutMode.CursorRow < 0 || (UINT32)mTextOutMode.CursorRow >= TB376FC_TEXT_ROWS) {
    mTextOutMode.CursorRow = 0;
  }

  TextGetColors (&FgRgb, &BgRgb);
  Status = EFI_SUCCESS;

  while (*String != 0U) {
    CHAR16  Ch = *String++;

    if (Ch == 0x000DU) { /* '\r' */
      mTextOutMode.CursorColumn = 0;
      continue;
    }

    if (Ch == 0x000AU) { /* '\n' */
      TextAdvanceRow (BgRgb);
      continue;
    }

    if (Ch == 0x0008U) { /* '\b' */
      if (mTextOutMode.CursorColumn > 0) {
        UINT32  Px;
        UINT32  Py;
        mTextOutMode.CursorColumn--;
        Px = TB376FC_TEXT_MARGIN_X + (UINT32)mTextOutMode.CursorColumn * TB376FC_TEXT_CELL_W;
        Py = TB376FC_TEXT_MARGIN_Y + (UINT32)mTextOutMode.CursorRow * TB376FC_TEXT_CELL_H;
        Tb376fcSafeDrawChar (mGopWindow, Px, Py, ' ', TB376FC_TEXT_SCALE, FgRgb, BgRgb);
      }

      continue;
    }

    {
      UINT32  Px = TB376FC_TEXT_MARGIN_X + (UINT32)mTextOutMode.CursorColumn * TB376FC_TEXT_CELL_W;
      UINT32  Py = TB376FC_TEXT_MARGIN_Y + (UINT32)mTextOutMode.CursorRow * TB376FC_TEXT_CELL_H;
      CHAR8   Ascii;

      if (Ch >= 0x0020U && Ch <= 0x007EU) {
        Ascii = (CHAR8)Ch;
      } else {
        Ascii  = '?';
        Status = EFI_WARN_UNKNOWN_GLYPH;
      }

      Tb376fcSafeDrawChar (mGopWindow, Px, Py, Ascii, TB376FC_TEXT_SCALE, FgRgb, BgRgb);
    }

    mTextOutMode.CursorColumn++;
    if ((UINT32)mTextOutMode.CursorColumn >= TB376FC_TEXT_COLS) {
      mTextOutMode.CursorColumn = 0;
      TextAdvanceRow (BgRgb);
    }
  }

  Tb376fcDisplayBarrier ();
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
TextTestString (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN CHAR16                           *String
  )
{
  if (This == NULL || String == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  while (*String != 0U) {
    CHAR16  Ch = *String++;
    if (Ch != 0x0008U && Ch != 0x000AU && Ch != 0x000DU && (Ch < 0x0020U || Ch > 0x007EU)) {
      return EFI_UNSUPPORTED;
    }
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
TextQueryMode (
  IN  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN  UINTN                            ModeNumber,
  OUT UINTN                            *Columns,
  OUT UINTN                            *Rows
  )
{
  if (This == NULL || Columns == NULL || Rows == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (ModeNumber != 0U) {
    return EFI_UNSUPPORTED;
  }

  *Columns = TB376FC_TEXT_COLS;
  *Rows    = TB376FC_TEXT_ROWS;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
TextSetMode (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN UINTN                            ModeNumber
  )
{
  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (ModeNumber != 0U) {
    return EFI_UNSUPPORTED;
  }

  mTextOutMode.Mode = 0;
  return TextClearScreen (This);
}

STATIC
EFI_STATUS
EFIAPI
TextSetAttribute (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN UINTN                            Attribute
  )
{
  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if ((Attribute & ~(UINTN)0x7FU) != 0U) {
    return EFI_UNSUPPORTED;
  }

  mTextOutMode.Attribute = (INT32)Attribute;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
TextSetCursorPosition (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN UINTN                            Column,
  IN UINTN                            Row
  )
{
  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (Column >= TB376FC_TEXT_COLS || Row >= TB376FC_TEXT_ROWS) {
    return EFI_UNSUPPORTED;
  }

  mTextOutMode.CursorColumn = (INT32)Column;
  mTextOutMode.CursorRow    = (INT32)Row;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
TextEnableCursor (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN BOOLEAN                          Visible
  )
{
  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  mTextOutMode.CursorVisible = Visible ? TRUE : FALSE;
  return EFI_SUCCESS;
}

STATIC EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  mTextOut = {
  TextReset,
  TextOutputString,
  TextTestString,
  TextQueryMode,
  TextSetMode,
  TextSetAttribute,
  TextClearScreen,
  TextSetCursorPosition,
  TextEnableCursor,
  &mTextOutMode
};

EFI_STATUS
EFIAPI
GopConsoleDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_HANDLE  Handle;

  (VOID)ImageHandle;
  if (gBS == NULL || gBS->InstallMultipleProtocolInterfaces == NULL || mGopWindow == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  mGopMode.FrameBufferBase = (EFI_PHYSICAL_ADDRESS)(UINTN)mGopWindow;
  mGopMode.FrameBufferSize = (UINTN)TB376FC_SAFE_FB_BYTES;

  mTextOutMode.Mode          = 0;
  mTextOutMode.Attribute     = (INT32)EFI_TEXT_ATTR (EFI_LIGHTGRAY, EFI_BLACK);
  mTextOutMode.CursorColumn  = 0;
  mTextOutMode.CursorRow     = 0;
  mTextOutMode.CursorVisible = FALSE;
  Tb376fcSafeFillRect (mGopWindow, 0U, 0U, TB376FC_SAFE_FB_WIDTH, TB376FC_SAFE_FB_HEIGHT, 0x000000U);
  Tb376fcDisplayBarrier ();

  Handle = NULL;
  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Handle,
                  &gEfiDevicePathProtocolGuid,
                  &mGopDevicePath,
                  &gEfiGraphicsOutputProtocolGuid,
                  &mGop,
                  &gEfiSimpleTextOutProtocolGuid,
                  &mTextOut,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (SystemTable != NULL) {
    SystemTable->ConsoleOutHandle    = Handle;
    SystemTable->ConOut              = &mTextOut;
    SystemTable->StandardErrorHandle = Handle;
    SystemTable->StdErr              = &mTextOut;

    if (gBS->CalculateCrc32 != NULL && SystemTable->Hdr.HeaderSize >= sizeof (EFI_TABLE_HEADER)) {
      UINT32  Crc = 0U;
      SystemTable->Hdr.CRC32 = 0U;
      if (!EFI_ERROR (gBS->CalculateCrc32 (SystemTable, SystemTable->Hdr.HeaderSize, &Crc))) {
        SystemTable->Hdr.CRC32 = Crc;
      }
    }
  }

  return EFI_SUCCESS;
}
