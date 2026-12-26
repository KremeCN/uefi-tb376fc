/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/HobLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/Reset.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/UniXNULoader.h>
#include <Protocol/UniXNUMenuPlugin.h>
#include "SafeDisplay.h"
#include "SpmiKeypadDxe.h"

#define INSPECTOR_POLL_100NS         1000000ULL /* 100 ms */
#define INSPECTOR_NO_INPUT_MAX_TICKS 50U        /* 5 seconds */
#define INSPECTOR_FONT_SCALE         3U

STATIC EFI_GUID  mEntryArgHobGuid = {
  0xdaee82e6, 0x8090, 0x4e72, { 0xbf, 0xb9, 0x78, 0xc1, 0x3c, 0xd4, 0xe3, 0x59 }
};
STATIC EFI_GUID  mSpmiKeypadDiagGuid = TB376FC_SPMI_KEYPAD_DIAG_GUID;

STATIC CONST CHAR16  mInspectorTitle[] = {
  'T', 'B', '3', '7', '6', 'F', 'C', ' ',
  'I', 'n', 's', 'p', 'e', 'c', 't', 'o', 'r', 0
};
STATIC CONST CHAR16  mInspectorStatus[] = {
  'V', 'o', 'l', '+', '/', 'V', 'o', 'l', '-', ':', ' ',
  'l', 'i', 'v', 'e', ' ', 'k', 'e', 'y', ' ', 't', 'e', 's', 't', ' ', '|', ' ',
  'P', 'o', 'w', 'e', 'r', ':', ' ',
  'r', 'e', 't', 'u', 'r', 'n', ' ', 't', 'o', ' ', 'm', 'e', 'n', 'u', 0
};

STATIC VOID
AppendStr (CHAR8 *Buf, UINTN Cap, CONST CHAR8 *Str)
{
  UINTN  Len = 0U, Idx = 0U;
  while ((Len < Cap) && (Buf[Len] != '\0')) { Len++; }
  while ((Len + 1U < Cap) && (Str[Idx] != '\0')) { Buf[Len++] = Str[Idx++]; }
  if (Len < Cap) { Buf[Len] = '\0'; }
}

STATIC VOID
AppendHex (CHAR8 *Buf, UINTN Cap, UINT64 Val, UINTN Digits)
{
  UINTN  Len = 0U, Idx;
  while ((Len < Cap) && (Buf[Len] != '\0')) { Len++; }
  if (Len + 2U + Digits >= Cap) { return; }
  Buf[Len++] = '0';
  Buf[Len++] = 'x';
  for (Idx = 0U; Idx < Digits; Idx++) {
    UINTN  Nib = (UINTN)((Val >> ((Digits - 1U - Idx) * 4U)) & 0xFU);
    Buf[Len++] = (CHAR8)((Nib < 10U) ? ('0' + Nib) : ('A' + (Nib - 10U)));
  }
  Buf[Len] = '\0';
}

STATIC VOID
FillBufRect (
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Buf,
  UINT32                         BufW,
  UINT32                         BufH,
  UINT32                         X,
  UINT32                         Y,
  UINT32                         W,
  UINT32                         H,
  UINT32                         Rgb
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Px;
  UINT32                         Row, Col, EndX, EndY;
  if ((X >= BufW) || (Y >= BufH) || (W == 0U) || (H == 0U)) { return; }
  EndX = (W > BufW - X) ? BufW : (X + W);
  EndY = (H > BufH - Y) ? BufH : (Y + H);
  Px.Blue     = (UINT8)(Rgb & 0xFFU);
  Px.Green    = (UINT8)((Rgb >> 8) & 0xFFU);
  Px.Red      = (UINT8)((Rgb >> 16) & 0xFFU);
  Px.Reserved = 0U;
  for (Row = Y; Row < EndY; Row++) {
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Dst = Buf + (UINTN)Row * (UINTN)BufW;
    for (Col = X; Col < EndX; Col++) { Dst[Col] = Px; }
  }
}

STATIC UINT32
DrawBufStr (
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Buf,
  UINT32                         BufW,
  UINT32                         BufH,
  UINT32                         X,
  UINT32                         Y,
  CONST CHAR8                    *Str,
  UINT32                         Scale,
  UINT32                         FgRgb,
  UINT32                         BgRgb
  )
{
  UINT32  CurX = X;
  while (*Str != '\0') {
    UINT8        UCh = (UINT8)*Str++;
    CONST UINT8  *Glyph;
    UINT32       Gr, Gc;
    if ((UCh < 0x20U) || (UCh > 0x7EU)) { UCh = (UINT8)'?'; }
    Glyph = mTb376fcFont8x8[UCh - 0x20U];
    FillBufRect (Buf, BufW, BufH, CurX, Y, 8U * Scale, 10U * Scale, BgRgb);
    for (Gr = 0U; Gr < 8U; Gr++) {
      UINT8  Bits = Glyph[Gr];
      for (Gc = 0U; Gc < 8U; Gc++) {
        if ((Bits & (UINT8)(0x80U >> Gc)) != 0U) {
          FillBufRect (Buf, BufW, BufH, CurX + Gc * Scale, Y + Gr * Scale, Scale, Scale, FgRgb);
        }
      }
    }
    if (CurX >= BufW - 8U * Scale) { return BufW; }
    CurX += 8U * Scale;
  }
  return CurX;
}

STATIC VOID
RenderInspectorCard (
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Buf,
  UINT32                         W,
  UINT32                         H,
  UINT64                         FdtAddr,
  UINT32                         FdtSize,
  BOOLEAN                        DarwinPresent,
  UINT32                         DarwinRev,
  BOOLEAN                        ResetReady,
  CONST TB376FC_SPMI_KEYPAD_DIAG *Diag,
  UINT8                          PonSts,
  UINT8                          VolUpSts,
  UINT8                          Mask
  )
{
  STATIC CONST CHAR8  BadgeLabels[3][10] = { " [VOL+] ", " [VOL-] ", " [PWR]  " };
  STATIC CONST UINT8  BadgeBits[3]       = {
    TB376FC_KEYPAD_MASK_VOL_UP, TB376FC_KEYPAD_MASK_VOL_DOWN, TB376FC_KEYPAD_MASK_POWER
  };
  UINT32  PadX = (W > 96U) ? 32U : 4U, PadY = (H > 96U) ? 16U : 4U;
  UINT32  CardW = (W > PadX * 2U) ? (W - PadX * 2U) : W;
  UINT32  CardH = (H > PadY * 2U) ? (H - PadY * 2U) : H;
  UINT32  TextX = PadX + 28U, LineY = PadY + 24U, StepY = 44U, BadgeX, Idx;
  CHAR8   Line[112];

  FillBufRect (Buf, W, H, 0U, 0U, W, H, 0x0B0C0FU);
  if ((CardW > 6U) && (CardH > 6U)) {
    FillBufRect (Buf, W, H, PadX, PadY, CardW, 3U, 0x2A6F8EU);
    FillBufRect (Buf, W, H, PadX, PadY + CardH - 3U, CardW, 3U, 0x2A6F8EU);
    FillBufRect (Buf, W, H, PadX, PadY + 3U, 3U, CardH - 6U, 0x2A6F8EU);
    FillBufRect (Buf, W, H, PadX + CardW - 3U, PadY + 3U, 3U, CardH - 6U, 0x2A6F8EU);
    FillBufRect (Buf, W, H, PadX + 3U, PadY + 3U, CardW - 6U, CardH - 6U, 0x131822U);
  }

  DrawBufStr (Buf, W, H, TextX, LineY, "TB376FC UEFI HARDWARE & PROTOCOL INSPECTOR", INSPECTOR_FONT_SCALE, 0x55FFFFU, 0x131822U);
  LineY += StepY + 8U;

  Line[0] = '\0';
  AppendStr (Line, sizeof (Line), "FDT    : x0=");
  AppendHex (Line, sizeof (Line), FdtAddr, 16U);
  AppendStr (Line, sizeof (Line), " totalsize=");
  AppendHex (Line, sizeof (Line), FdtSize, 8U);
  DrawBufStr (Buf, W, H, TextX, LineY, Line, INSPECTOR_FONT_SCALE, 0xE6EDF3U, 0x131822U);
  LineY += StepY;

  Line[0] = '\0';
  AppendStr (Line, sizeof (Line), "DARWIN : ");
  if (DarwinPresent) {
    AppendStr (Line, sizeof (Line), "PRESENT rev=");
    AppendHex (Line, sizeof (Line), DarwinRev, 8U);
  } else {
    AppendStr (Line, sizeof (Line), "MISSING");
  }
  DrawBufStr (Buf, W, H, TextX, LineY, Line, INSPECTOR_FONT_SCALE, DarwinPresent ? 0x55FF55U : 0xFF5555U, 0x131822U);
  LineY += StepY;

  DrawBufStr (
    Buf, W, H, TextX, LineY,
    ResetReady ? "RESET  : PSCI SMC READY" : "RESET  : MISSING",
    INSPECTOR_FONT_SCALE, ResetReady ? 0x55FF55U : 0xFF5555U, 0x131822U
    );
  LineY += StepY;

  Line[0] = '\0';
  AppendStr (Line, sizeof (Line), "SPMI   : hw=");
  AppendHex (Line, sizeof (Line), (Diag != NULL) ? Diag->HwVersion : 0U, 8U);
  AppendStr (Line, sizeof (Line), " pon(0x0013)=");
  if ((Diag != NULL) && (Diag->PonApid >= 0)) { AppendHex (Line, sizeof (Line), (UINT32)Diag->PonApid, 4U); }
  else { AppendStr (Line, sizeof (Line), "NONE"); }
  AppendStr (Line, sizeof (Line), " vup(0x018D)=");
  if ((Diag != NULL) && (Diag->VolUpApid >= 0)) { AppendHex (Line, sizeof (Line), (UINT32)Diag->VolUpApid, 4U); }
  else { AppendStr (Line, sizeof (Line), "NONE"); }
  DrawBufStr (Buf, W, H, TextX, LineY, Line, INSPECTOR_FONT_SCALE, 0xE6EDF3U, 0x131822U);
  LineY += StepY;

  Line[0] = '\0';
  AppendStr (Line, sizeof (Line), "RT_STS : PON=");
  AppendHex (Line, sizeof (Line), PonSts, 2U);
  AppendStr (Line, sizeof (Line), " GPIO6=");
  AppendHex (Line, sizeof (Line), VolUpSts, 2U);
  AppendStr (Line, sizeof (Line), " KeyEvents=");
  AppendHex (Line, sizeof (Line), (Diag != NULL) ? Diag->KeyEvents : 0U, 8U);
  DrawBufStr (Buf, W, H, TextX, LineY, Line, INSPECTOR_FONT_SCALE, 0xFFFF55U, 0x131822U);
  LineY += StepY + 10U;

  BadgeX = DrawBufStr (Buf, W, H, TextX, LineY, "KEYS   : ", INSPECTOR_FONT_SCALE, 0xE6EDF3U, 0x131822U);
  for (Idx = 0U; Idx < 3U; Idx++) {
    BOOLEAN  Active = ((Mask & BadgeBits[Idx]) != 0U);
    BadgeX = DrawBufStr (
               Buf, W, H, BadgeX, LineY, BadgeLabels[Idx], INSPECTOR_FONT_SCALE,
               Active ? 0x0B0C0FU : 0x9DA7B3U, Active ? 0x00FFAAU : 0x222A38U
               ) + 18U;
  }
}

STATIC EFI_STATUS EFIAPI
InspectorPluginRun (
  IN UNIXNU_MENU_PLUGIN_PROTOCOL     *This,
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL    *Gop,
  IN CONST UNIXNU_PLUGIN_RECT        *Content,
  IN UNIXNU_MENU_PLUGIN_DRAW_STATUS  DrawStatus
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Buf = NULL;
  UNIXNU_LOADER_PROTOCOL         *Darwin = NULL;
  VOID                           *ResetArch = NULL;
  TB376FC_SPMI_KEYPAD_DIAG       *Diag = NULL;
  EFI_HOB_GUID_TYPE              *FdtHob;
  EFI_EVENT                      TimerEvent = NULL;
  UINT64                         Pixels, FdtAddr = 0ULL;
  UINT32                         FdtSize = 0U, PrevEvents = 0U, Ticks = 0U;
  UINT8                          PonSts = 0U, VolUpSts = 0U, Mask = 0U;
  UINT8                          PrevPon = 0xFFU, PrevVol = 0xFFU, PrevMask = 0xFFU;
  BOOLEAN                        DarwinOk, ResetOk, InputReady, ExitRequested = FALSE;

  if ((This == NULL) || (Gop == NULL) || (Content == NULL) || (gBS == NULL) ||
      (Content->Width == 0U) || (Content->Height == 0U))
  {
    return EFI_INVALID_PARAMETER;
  }

  Pixels = (UINT64)Content->Width * (UINT64)Content->Height;
  if (Pixels > (MAX_UINTN / sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL))) {
    return EFI_OUT_OF_RESOURCES;
  }
  if (EFI_ERROR (gBS->AllocatePool (EfiBootServicesData, (UINTN)Pixels * sizeof (*Buf), (VOID **)&Buf)) || (Buf == NULL)) {
    return EFI_OUT_OF_RESOURCES;
  }

  FdtHob = GetFirstGuidHob (&mEntryArgHobGuid);
  if ((FdtHob != NULL) && (GET_GUID_HOB_DATA_SIZE (FdtHob) >= sizeof (UINT64))) {
    CopyMem (&FdtAddr, GET_GUID_HOB_DATA (FdtHob), sizeof (FdtAddr));
    if (FdtAddr != 0ULL) {
      CONST UINT8  *Hdr = (CONST UINT8 *)(UINTN)FdtAddr;
      if ((((UINT32)Hdr[0] << 24) | ((UINT32)Hdr[1] << 16) | ((UINT32)Hdr[2] << 8) | Hdr[3]) == 0xD00DFEEDU) {
        FdtSize = ((UINT32)Hdr[4] << 24) | ((UINT32)Hdr[5] << 16) | ((UINT32)Hdr[6] << 8) | Hdr[7];
      }
    }
  }

  DarwinOk   = !EFI_ERROR (gBS->LocateProtocol (&gUniXNULoaderProtocolGuid, NULL, (VOID **)&Darwin)) && (Darwin != NULL);
  ResetOk    = !EFI_ERROR (gBS->LocateProtocol (&gEfiResetArchProtocolGuid, NULL, &ResetArch));
  (VOID)gBS->LocateProtocol (&mSpmiKeypadDiagGuid, NULL, (VOID **)&Diag);
  InputReady = (Diag != NULL) && (Diag->InputInstalled != 0U);

  if (DrawStatus != NULL) {
    DrawStatus (This, 0U, mInspectorStatus);
  }

  if (!EFI_ERROR (gBS->CreateEvent (EVT_TIMER, TPL_CALLBACK, NULL, NULL, &TimerEvent))) {
    (VOID)gBS->SetTimer (TimerEvent, TimerPeriodic, INSPECTOR_POLL_100NS);
  }

  while (!ExitRequested) {
    UINT32  CurEvents = (Diag != NULL) ? Diag->KeyEvents : 0U;
    if ((Diag != NULL) && (Diag->SampleRaw != NULL)) {
      if (EFI_ERROR (Diag->SampleRaw (&PonSts, &VolUpSts, &Mask))) {
        PonSts   = Diag->LastPonRtSts;
        VolUpSts = Diag->LastVolUpRtSts;
        Mask     = 0U;
      }
    }
    if ((PonSts != PrevPon) || (VolUpSts != PrevVol) || (Mask != PrevMask) || (CurEvents != PrevEvents)) {
      RenderInspectorCard (Buf, Content->Width, Content->Height, FdtAddr, FdtSize, DarwinOk, DarwinOk ? Darwin->Revision : 0U, ResetOk, Diag, PonSts, VolUpSts, Mask);
      (VOID)Gop->Blt (Gop, Buf, EfiBltBufferToVideo, 0U, 0U, Content->X, Content->Y, Content->Width, Content->Height, (UINTN)Content->Width * sizeof (*Buf));
      PrevPon    = PonSts;
      PrevVol    = VolUpSts;
      PrevMask   = Mask;
      PrevEvents = CurEvents;
    }

    if (TimerEvent != NULL) {
      EFI_EVENT  Events[2];
      UINTN      EventCount = 1U, Signaled = 0U;
      Events[0] = TimerEvent;
      if ((gST != NULL) && (gST->ConIn != NULL) && (gST->ConIn->WaitForKey != NULL)) {
        Events[EventCount++] = gST->ConIn->WaitForKey;
      }
      if (EFI_ERROR (gBS->WaitForEvent (EventCount, Events, &Signaled))) { break; }
      if (Signaled == 0U) { Ticks++; }
    } else {
      if (gBS->Stall != NULL) { gBS->Stall (100000U); }
      Ticks++;
    }

    if ((gST != NULL) && (gST->ConIn != NULL) && (gST->ConIn->ReadKeyStroke != NULL)) {
      EFI_INPUT_KEY  Key;
      while (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
        if ((Key.UnicodeChar == CHAR_CARRIAGE_RETURN) || (Key.UnicodeChar == CHAR_LINEFEED) ||
            (Key.UnicodeChar == (CHAR16)' ') || (Key.ScanCode == SCAN_ESC))
        {
          ExitRequested = TRUE;
          break;
        }
      }
    }
    if (!InputReady && (Ticks >= INSPECTOR_NO_INPUT_MAX_TICKS)) {
      break;
    }
  }

  if (TimerEvent != NULL) {
    gBS->SetTimer (TimerEvent, TimerCancel, 0U);
    gBS->CloseEvent (TimerEvent);
  }
  gBS->FreePool (Buf);
  return EFI_SUCCESS;
}

STATIC UNIXNU_MENU_PLUGIN_PROTOCOL  mInspectorPlugin = {
  UNIXNU_MENU_PLUGIN_PROTOCOL_SIGNATURE,
  UNIXNU_MENU_PLUGIN_PROTOCOL_VERSION,
  mInspectorTitle,
  InspectorPluginRun
};

EFI_STATUS EFIAPI
InspectorPluginDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_HANDLE  Handle = NULL;
  (VOID)ImageHandle;
  (VOID)SystemTable;
  if ((gBS == NULL) || (gBS->InstallMultipleProtocolInterfaces == NULL)) {
    return EFI_INVALID_PARAMETER;
  }
  return gBS->InstallMultipleProtocolInterfaces (&Handle, &gUniXNUMenuPluginProtocolGuid, &mInspectorPlugin, NULL);
}
