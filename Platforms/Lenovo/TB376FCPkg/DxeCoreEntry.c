/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CpuExceptionHandlerLib.h>
#include <Library/DxeCoreEntryPoint.h>
#include <Library/HobLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/Cpu.h>
#include <Protocol/DevicePath.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/HardwareInterrupt.h>
#include <Protocol/Metronome.h>
#include <Protocol/Reset.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/SimpleTextOut.h>
#include <Protocol/Timer.h>
#include <Protocol/UniXNULoader.h>
#include <Protocol/UniXNUMenuPlugin.h>
#include <Protocol/WatchdogTimer.h>
#include "BootMarker.h"
#include "SafeDisplay.h"
#include "OfflineApp.h"
#include "SpmiKeypadDxe.h"
#include "HighDramWindowDxe.h"
#include "TrailingPayloadDiskDxe.h"

extern EFI_HANDLE        gDxeCoreImageHandle;
extern EFI_SYSTEM_TABLE  *gDxeCoreST;

VOID  *gHobList = NULL;

STATIC EFI_GUID  mAppGuid                = TB376FC_OFFLINE_RESULT_GUID;
STATIC EFI_GUID  mRamGuid                = TB376FC_RAM_SERVICE_RESULT_GUID;
STATIC EFI_GUID  mSpmiDiagGuid           = TB376FC_SPMI_KEYPAD_DIAG_GUID;
STATIC EFI_GUID  mStage6WindowDiagGuid   = TB376FC_STAGE6_WINDOW_DIAG_GUID;
STATIC EFI_GUID  mStage6FallbackDiagGuid = TB376FC_STAGE6_FALLBACK_DIAG_GUID;
STATIC EFI_GUID  mEntryArgGuid           = {
  0xdaee82e6, 0x8090, 0x4e72, { 0xbf, 0xb9, 0x78, 0xc1, 0x3c, 0xd4, 0xe3, 0x59 }
};
STATIC EFI_GUID  mInitrdVendorGuid = {
  0xa9c6827c, 0x1bd8, 0x410c, { 0x88, 0x5a, 0xc4, 0x65, 0x00, 0xf7, 0xd8, 0x36 }
};
STATIC EFI_GUID  mStage6FallbackVendorGuid = TB376FC_STAGE6_FALLBACK_DP_GUID;
STATIC EFI_GUID  mUniXnuFileGuid           = {
  0x9b665204, 0xa133, 0x47a2, { 0x93, 0x96, 0x9e, 0x2b, 0x37, 0x0a, 0x4e, 0x25 }
};

/* Explicit CHAR16 arrays avoid merged .rodata.str2.2 UTF-16 string sections. */
STATIC CONST CHAR16  mSmokePath[] = {
  '\\', 'E', 'F', 'I', '\\', 'U', 'N', 'I', 'X', 'N', 'U', '\\',
  'S', 'M', 'O', 'K', 'E', '.', 'T', 'X', 'T', 0
};
STATIC CONST CHAR16  mTomlPath[] = {
  '\\', 'E', 'F', 'I', '\\', 'U', 'n', 'i', 'X', 'N', 'U', '\\',
  'u', 'n', 'i', 'x', 'n', 'u', '.', 't', 'o', 'm', 'l', 0
};
STATIC CONST CHAR16  mKernelPath[] = {
  '\\', 'E', 'F', 'I', '\\', 'U', 'n', 'i', 'X', 'N', 'U', '\\',
  'P', 'a', 'y', 'l', 'o', 'a', 'd', 's', '\\',
  'k', 'e', 'r', 'n', 'e', 'l', '.', 'm', 'a', 'c', 'h', 'o', 0
};

STATIC CONST CHAR8  mExpectedTomlPrefix[] = "version = 1";

STATIC volatile UINT64  mTimerCallbacks = 0;

STATIC VOID EFIAPI
Tb376fcTestTimerNotify (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  (VOID)Event;
  (VOID)Context;
  mTimerCallbacks++;
}

STATIC VOID
AsciiToWide (
  IN  CONST CHAR8  *Src,
  OUT CHAR16       *Dst,
  IN  UINTN        MaxChars
  )
{
  UINTN  Idx;

  if (MaxChars == 0) {
    return;
  }

  for (Idx = 0; Idx + 1 < MaxChars && Src[Idx] != '\0'; ++Idx) {
    Dst[Idx] = (CHAR16)(UINT8)Src[Idx];
  }

  Dst[Idx] = 0;
}

STATIC VOID
AppendHex (
  OUT CHAR8   *Buf,
  IN  UINTN   Cap,
  IN  UINT64  Val,
  IN  UINTN   Digits
  )
{
  UINTN  Len = 0;
  UINTN  Idx;

  while (Len < Cap && Buf[Len] != '\0') {
    Len++;
  }

  if (Len + 2 + Digits >= Cap) {
    return;
  }

  Buf[Len++] = '0';
  Buf[Len++] = 'x';
  for (Idx = 0; Idx < Digits; ++Idx) {
    UINTN  Nibble = (UINTN)((Val >> ((Digits - 1U - Idx) * 4U)) & 0xFU);
    Buf[Len++] = (CHAR8)(Nibble < 10U ? ('0' + Nibble) : ('A' + (Nibble - 10U)));
  }

  Buf[Len] = '\0';
}

STATIC VOID
AppendStr (
  OUT CHAR8        *Buf,
  IN  UINTN        Cap,
  IN  CONST CHAR8  *Str
  )
{
  UINTN  Len = 0;
  UINTN  Idx = 0;

  while (Len < Cap && Buf[Len] != '\0') {
    Len++;
  }

  while (Len + 1 < Cap && Str[Idx] != '\0') {
    Buf[Len++] = Str[Idx++];
  }

  if (Len < Cap) {
    Buf[Len] = '\0';
  }
}

STATIC VOID
ConsoleLine (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *ConOut,
  IN UINTN                            Attr,
  IN CONST CHAR8                      *Line
  )
{
  CHAR16  Wide[128];

  if (ConOut == NULL) {
    return;
  }

  ConOut->SetAttribute (ConOut, Attr);
  AsciiToWide (Line, Wide, ARRAY_SIZE (Wide));
  ConOut->OutputString (ConOut, Wide);
  Wide[0] = '\r';
  Wide[1] = '\n';
  Wide[2] = 0;
  ConOut->OutputString (ConOut, Wide);
}

STATIC BOOLEAN
HasVendorDevicePathGuid (
  IN EFI_HANDLE      Handle,
  IN CONST EFI_GUID  *ExpectedGuid
  )
{
  EFI_DEVICE_PATH_PROTOCOL  *Dp = NULL;
  CONST VENDOR_DEVICE_PATH  *Vendor;
  UINTN                     Len;

  if (EFI_ERROR (gBS->HandleProtocol (Handle, &gEfiDevicePathProtocolGuid, (VOID **)&Dp)) ||
      (Dp == NULL))
  {
    return FALSE;
  }

  Len = (UINTN)Dp->Length[0] | ((UINTN)Dp->Length[1] << 8);
  if ((Dp->Type != HARDWARE_DEVICE_PATH) ||
      (Dp->SubType != HW_VENDOR_DP) ||
      (Len != sizeof (VENDOR_DEVICE_PATH)))
  {
    return FALSE;
  }

  Vendor = (CONST VENDOR_DEVICE_PATH *)Dp;
  return (CompareMem (&Vendor->Guid, ExpectedGuid, sizeof (EFI_GUID)) == 0);
}

STATIC BOOLEAN
CheckVolumeFiles (
  IN  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs,
  IN  BOOLEAN                          IsTrailingPayload,
  OUT UINT64                           *OutTomlBytes,
  OUT CHAR8                            *OutSmokePreview,
  IN  UINTN                            PreviewCap
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *Root       = NULL;
  EFI_FILE_PROTOCOL  *SmokeFile  = NULL;
  EFI_FILE_PROTOCOL  *TomlFile   = NULL;
  EFI_FILE_PROTOCOL  *KernelFile = NULL;
  UINT8              SmokeBuf[64];
  UINT8              TomlBuf[1024];
  UINT8              MachoHdr[4];
  UINTN              SmokeSize = 0;
  UINTN              TomlSize;
  UINTN              MachoHdrSize;
  UINTN              Idx;
  BOOLEAN            HasSmoke = FALSE;

  if (Fs == NULL) {
    return FALSE;
  }

  Status = Fs->OpenVolume (Fs, &Root);
  if (EFI_ERROR (Status) || (Root == NULL)) {
    return FALSE;
  }

  Status = Root->Open (Root, &SmokeFile, (CHAR16 *)mSmokePath, EFI_FILE_MODE_READ, 0);
  if (!EFI_ERROR (Status) && (SmokeFile != NULL)) {
    ZeroMem (SmokeBuf, sizeof (SmokeBuf));
    SmokeSize = sizeof (SmokeBuf) - 1U;
    if (!EFI_ERROR (SmokeFile->Read (SmokeFile, &SmokeSize, SmokeBuf)) && (SmokeSize > 0U)) {
      HasSmoke = TRUE;
    }

    SmokeFile->Close (SmokeFile);
  }

  Status = Root->Open (Root, &TomlFile, (CHAR16 *)mTomlPath, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status) || (TomlFile == NULL)) {
    Root->Close (Root);
    return FALSE;
  }

  ZeroMem (TomlBuf, sizeof (TomlBuf));
  TomlSize = sizeof (TomlBuf) - 1U;
  Status   = TomlFile->Read (TomlFile, &TomlSize, TomlBuf);
  TomlFile->Close (TomlFile);
  if (EFI_ERROR (Status) || (TomlSize < sizeof (mExpectedTomlPrefix) - 1U) ||
      (CompareMem (TomlBuf, mExpectedTomlPrefix, sizeof (mExpectedTomlPrefix) - 1U) != 0))
  {
    Root->Close (Root);
    return FALSE;
  }

  Status = Root->Open (Root, &KernelFile, (CHAR16 *)mKernelPath, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status) || (KernelFile == NULL)) {
    Root->Close (Root);
    return FALSE;
  }

  ZeroMem (MachoHdr, sizeof (MachoHdr));
  MachoHdrSize = sizeof (MachoHdr);
  Status       = KernelFile->Read (KernelFile, &MachoHdrSize, MachoHdr);
  KernelFile->Close (KernelFile);
  Root->Close (Root);
  if (EFI_ERROR (Status) || (MachoHdrSize != 4U) ||
      (MachoHdr[0] != 0xCFU) || (MachoHdr[1] != 0xFAU) ||
      (MachoHdr[2] != 0xEDU) || (MachoHdr[3] != 0xFEU))
  {
    return FALSE;
  }

  *OutTomlBytes = (UINT64)TomlSize;
  if (PreviewCap > 0) {
    OutSmokePreview[0] = '\0';
    if (HasSmoke) {
      for (Idx = 0; Idx < SmokeSize && Idx + 1 < PreviewCap; ++Idx) {
        CHAR8  Ch = (CHAR8)SmokeBuf[Idx];
        if ((Ch == '\r') || (Ch == '\n')) {
          break;
        }

        OutSmokePreview[Idx] = Ch;
      }

      OutSmokePreview[Idx] = '\0';
    } else {
      AppendStr (
        OutSmokePreview,
        PreviewCap,
        IsTrailingPayload ? "TRAILING-FAT32-PAYLOAD" : "EXTERNAL-FAT-PAYLOAD"
        );
    }
  }

  return TRUE;
}

STATIC BOOLEAN
ConnectAndVerifyPayloadDisk (
  IN  CONST TB376FC_STAGE6_FALLBACK_DIAG  *FallbackDiag,
  OUT UINT64                              *OutInitrdSectors,
  OUT UINT64                              *OutFallbackSectors,
  OUT UINT64                              *OutFsCount,
  OUT UINT64                              *OutTomlBytes,
  OUT CHAR8                               *OutPreview,
  IN  UINTN                               PreviewCap
  )
{
  EFI_STATUS       Status;
  UINTN            Count = 0;
  EFI_HANDLE       *Handles = NULL;
  UINTN            Idx;
  BOOLEAN          Verified = FALSE;
  CONST EFI_GUID   *ExpectedGuid;

  *OutInitrdSectors   = 0;
  *OutFallbackSectors = 0;
  *OutFsCount         = 0;
  *OutTomlBytes       = 0;
  if (PreviewCap > 0) {
    OutPreview[0] = '\0';
  }

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status) || (Handles == NULL) || (Count == 0)) {
    AppendStr (OutPreview, PreviewCap, "no-blockio");
    return FALSE;
  }

  for (Idx = 0; Idx < Count; ++Idx) {
    EFI_BLOCK_IO_PROTOCOL  *Blk = NULL;
    if (!EFI_ERROR (gBS->HandleProtocol (Handles[Idx], &gEfiBlockIoProtocolGuid, (VOID **)&Blk)) &&
        (Blk != NULL) && (Blk->Media != NULL))
    {
      UINT64  Sectors = (UINT64)Blk->Media->LastBlock + 1ULL;
      if (HasVendorDevicePathGuid (Handles[Idx], &mInitrdVendorGuid)) {
        *OutInitrdSectors = Sectors;
      } else if (HasVendorDevicePathGuid (Handles[Idx], &mStage6FallbackVendorGuid)) {
        *OutFallbackSectors = Sectors;
      }
    }

    gBS->ConnectController (Handles[Idx], NULL, NULL, TRUE);
  }

  gBS->FreePool (Handles);
  Handles = NULL;

  Count  = 0;
  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiSimpleFileSystemProtocolGuid,
                  NULL,
                  &Count,
                  &Handles
                  );
  if (EFI_ERROR (Status) || (Handles == NULL) || (Count == 0)) {
    AppendStr (OutPreview, PreviewCap, "no-fat-fs");
    return FALSE;
  }

  *OutFsCount = (UINT64)Count;
  ExpectedGuid = ((FallbackDiag != NULL) && FallbackDiag->ExternalInitrdIsFat)
                 ? &mInitrdVendorGuid
                 : &mStage6FallbackVendorGuid;

  for (Idx = 0; Idx < Count && !Verified; ++Idx) {
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs = NULL;
    if (!HasVendorDevicePathGuid (Handles[Idx], ExpectedGuid)) {
      continue;
    }

    if (!EFI_ERROR (gBS->HandleProtocol (Handles[Idx], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) {
      Verified = CheckVolumeFiles (
                   Fs,
                   (BOOLEAN)((FallbackDiag != NULL) && FallbackDiag->TrailingPayloadInstalled),
                   OutTomlBytes,
                   OutPreview,
                   PreviewCap
                   );
    }
  }

  gBS->FreePool (Handles);
  if (!Verified && (PreviewCap > 0) && (OutPreview[0] == '\0')) {
    AppendStr (OutPreview, PreviewCap, "missing-toml-or-macho");
  }

  return Verified;
}

STATIC BOOLEAN
LaunchUniXnuFromDxeFv (
  OUT EFI_STATUS  *OutLoadStatus,
  OUT EFI_STATUS  *OutStartStatus
  )
{
  EFI_STATUS                Status;
  UINTN                     Count = 0;
  EFI_HANDLE                *Handles = NULL;
  UINTN                     Idx;
  EFI_DEVICE_PATH_PROTOCOL  *FoundVolumePath = NULL;
  EFI_HANDLE                ChildImage = NULL;
  UINTN                     ExitDataSize = 0;
  CHAR16                    *ExitData = NULL;
  struct {
    MEDIA_FW_VOL_DEVICE_PATH             Volume;
    MEDIA_FW_VOL_FILEPATH_DEVICE_PATH    File;
    EFI_DEVICE_PATH_PROTOCOL             End;
  } Path;

  *OutLoadStatus  = EFI_NOT_FOUND;
  *OutStartStatus = EFI_NOT_READY;

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiFirmwareVolume2ProtocolGuid,
                  NULL,
                  &Count,
                  &Handles
                  );
  if (EFI_ERROR (Status) || (Handles == NULL) || (Count == 0)) {
    return FALSE;
  }

  for (Idx = 0; Idx < Count; ++Idx) {
    EFI_DEVICE_PATH_PROTOCOL  *VolDp = NULL;
    if (!EFI_ERROR (gBS->HandleProtocol (Handles[Idx], &gEfiDevicePathProtocolGuid, (VOID **)&VolDp)) &&
        OfflineVolumePath (VolDp))
    {
      FoundVolumePath = VolDp;
      break;
    }
  }

  if (FoundVolumePath == NULL) {
    gBS->FreePool (Handles);
    return FALSE;
  }

  CopyMem (&Path.Volume, FoundVolumePath, sizeof (Path.Volume));
  gBS->FreePool (Handles);

  Path.File.Header.Type      = MEDIA_DEVICE_PATH;
  Path.File.Header.SubType   = MEDIA_PIWG_FW_FILE_DP;
  Path.File.Header.Length[0] = (UINT8)sizeof (Path.File);
  Path.File.Header.Length[1] = (UINT8)(sizeof (Path.File) >> 8);
  CopyMem (&Path.File.FvFileName, &mUniXnuFileGuid, sizeof (mUniXnuFileGuid));

  Path.End.Type      = END_DEVICE_PATH_TYPE;
  Path.End.SubType   = END_ENTIRE_DEVICE_PATH_SUBTYPE;
  Path.End.Length[0] = (UINT8)sizeof (Path.End);
  Path.End.Length[1] = 0;

  Status         = gBS->LoadImage (
                          FALSE,
                          gDxeCoreImageHandle,
                          &Path.Volume.Header,
                          NULL,
                          0,
                          &ChildImage
                          );
  *OutLoadStatus = Status;
  if (EFI_ERROR (Status)) {
    if (ChildImage != NULL) {
      gBS->UnloadImage (ChildImage);
    }

    return FALSE;
  }

  Status          = gBS->StartImage (ChildImage, &ExitDataSize, &ExitData);
  *OutStartStatus = Status;
  if (ExitData != NULL) {
    gBS->FreePool (ExitData);
  }

  return TRUE;
}

VOID EFIAPI
Tb376fcCoreProgress (
  UINT32  Stage
  )
{
  UINT32  Color = (Stage == 1) ? 0xFFFFFF : (Stage == 2) ? 0xFFFF00 : 0x00FF00;

  Tb376fcStageMarker ((volatile UINT8 *)(UINTN)TB376FC_RAW_FB_BASE, Color);
}

VOID EFIAPI
Tb376fcDispatchProgress (
  UINT32  Phase
  )
{
  UINT32  Color;

  if (Phase == 0) {
    return;
  }

  Color = (Phase == 1) ? 0xFFFF00 : (Phase == 2) ? 0xFFFFFF : 0x00FF00;
  Tb376fcStageMarker ((volatile UINT8 *)(UINTN)TB376FC_RAW_FB_BASE, Color);
}

VOID EFIAPI __attribute__((noinline))
Tb376fcPostDispatchDisplay (
  VOID
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL      *Gop = NULL;
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL   *ConOut = NULL;
  EFI_CPU_ARCH_PROTOCOL             *Cpu = NULL;
  EFI_HARDWARE_INTERRUPT_PROTOCOL   *Gic = NULL;
  EFI_TIMER_ARCH_PROTOCOL           *TimerArch = NULL;
  EFI_WATCHDOG_TIMER_ARCH_PROTOCOL  *Watchdog = NULL;
  EFI_METRONOME_ARCH_PROTOCOL       *Metronome = NULL;
  UNIXNU_LOADER_PROTOCOL            *Darwin = NULL;
  UNIXNU_MENU_PLUGIN_PROTOCOL       *Plugin = NULL;
  VOID                              *ResetArch = NULL;
  TB376FC_SPMI_KEYPAD_DIAG          *SpmiDiag = NULL;
  TB376FC_STAGE6_WINDOW_DIAG        *WindowDiag = NULL;
  TB376FC_STAGE6_FALLBACK_DIAG      *FallbackDiag = NULL;
  TB376FC_RAM_SERVICE_RESULT        *Ram = NULL;
  TB376FC_OFFLINE_RESULT            *App = NULL;
  EFI_HOB_GUID_TYPE                 *FdtHob;
  EFI_EVENT                         TestTimerEvent = NULL;
  UINT64                            FdtAddr = 0;
  UINT32                            FdtTotal = 0;
  UINT64                            TimerPeriod = 0;
  UINT64                            TimerTicks = 0;
  UINT64                            InitrdSectors = 0;
  UINT64                            FallbackSectors = 0;
  UINT64                            FsCount = 0;
  UINT64                            TomlBytes = 0;
  EFI_STATUS                        LoadStatus = EFI_NOT_READY;
  EFI_STATUS                        StartStatus = EFI_NOT_READY;
  CHAR8                             Preview[48];
  CHAR8                             Line[120];
  BOOLEAN                           CpuOk;
  BOOLEAN                           GicOk;
  BOOLEAN                           TimerArchOk;
  BOOLEAN                           WatchdogOk;
  BOOLEAN                           MetronomeOk;
  BOOLEAN                           TimerEventOk = FALSE;
  BOOLEAN                           GicTimerOk;
  BOOLEAN                           DarwinOk;
  BOOLEAN                           PsciOk;
  BOOLEAN                           PluginOk;
  BOOLEAN                           WindowOk;
  BOOLEAN                           FallbackPolicyOk;
  BOOLEAN                           GopOk;
  BOOLEAN                           RamOk;
  BOOLEAN                           AppOk;
  BOOLEAN                           GopRamOk;
  BOOLEAN                           FatOk;
  BOOLEAN                           FvLaunched;
  BOOLEAN                           UniXnuOk;
  BOOLEAN                           AllOk;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL     Banner;

  if ((gDxeCoreST == NULL) || (gBS == NULL)) {
    return;
  }

  FdtHob = GetFirstGuidHob (&mEntryArgGuid);
  if ((FdtHob != NULL) && (GET_GUID_HOB_DATA_SIZE (FdtHob) >= sizeof (UINT64))) {
    CopyMem (&FdtAddr, GET_GUID_HOB_DATA (FdtHob), sizeof (FdtAddr));
    if (FdtAddr != 0) {
      CONST UINT8  *Hdr = (CONST UINT8 *)(UINTN)FdtAddr;
      if (((UINT32)Hdr[0] << 24 | (UINT32)Hdr[1] << 16 | (UINT32)Hdr[2] << 8 | Hdr[3]) == 0xd00dfeedU) {
        FdtTotal = (UINT32)Hdr[4] << 24 | (UINT32)Hdr[5] << 16 | (UINT32)Hdr[6] << 8 | Hdr[7];
      }
    }
  }

  CpuOk       = !EFI_ERROR (gBS->LocateProtocol (&gEfiCpuArchProtocolGuid, NULL, (VOID **)&Cpu)) && (Cpu != NULL);
  GicOk       = !EFI_ERROR (gBS->LocateProtocol (&gHardwareInterruptProtocolGuid, NULL, (VOID **)&Gic)) && (Gic != NULL);
  TimerArchOk = !EFI_ERROR (gBS->LocateProtocol (&gEfiTimerArchProtocolGuid, NULL, (VOID **)&TimerArch)) &&
                (TimerArch != NULL) &&
                !EFI_ERROR (TimerArch->GetTimerPeriod (TimerArch, &TimerPeriod)) &&
                (TimerPeriod > 0);
  WatchdogOk  = !EFI_ERROR (gBS->LocateProtocol (&gEfiWatchdogTimerArchProtocolGuid, NULL, (VOID **)&Watchdog)) &&
                (Watchdog != NULL);
  MetronomeOk = !EFI_ERROR (gBS->LocateProtocol (&gEfiMetronomeArchProtocolGuid, NULL, (VOID **)&Metronome)) &&
                (Metronome != NULL);

  DarwinOk = !EFI_ERROR (gBS->LocateProtocol (&gUniXNULoaderProtocolGuid, NULL, (VOID **)&Darwin)) &&
             (Darwin != NULL) && (Darwin->Revision == UNIXNU_LOADER_REVISION) && (Darwin->Boot != NULL);
  PsciOk   = !EFI_ERROR (gBS->LocateProtocol (&gEfiResetArchProtocolGuid, NULL, &ResetArch)) &&
             (gDxeCoreST->RuntimeServices != NULL) && (gDxeCoreST->RuntimeServices->ResetSystem != NULL);
  PluginOk = !EFI_ERROR (gBS->LocateProtocol (&gUniXNUMenuPluginProtocolGuid, NULL, (VOID **)&Plugin)) &&
             (Plugin != NULL) &&
             (Plugin->Signature == UNIXNU_MENU_PLUGIN_PROTOCOL_SIGNATURE) &&
             (Plugin->Version == UNIXNU_MENU_PLUGIN_PROTOCOL_VERSION) &&
             (Plugin->Run != NULL);
  WindowOk = !EFI_ERROR (gBS->LocateProtocol (&mStage6WindowDiagGuid, NULL, (VOID **)&WindowDiag)) &&
             (WindowDiag != NULL) &&
             (WindowDiag->Base == TB376FC_STAGE6_WINDOW_BASE) &&
             (WindowDiag->Length == TB376FC_STAGE6_WINDOW_LENGTH) &&
             !EFI_ERROR (WindowDiag->MapStatus) &&
             WindowDiag->ProbeOk &&
             !EFI_ERROR (WindowDiag->AddStatus);
  FallbackPolicyOk = !EFI_ERROR (gBS->LocateProtocol (&mStage6FallbackDiagGuid, NULL, (VOID **)&FallbackDiag)) &&
                     (FallbackDiag != NULL) &&
                     (FallbackDiag->ExternalInitrdIsFat != FallbackDiag->FallbackInstalled);
  (VOID)gBS->LocateProtocol (&mSpmiDiagGuid, NULL, (VOID **)&SpmiDiag);

  GopOk = !EFI_ERROR (gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop)) &&
          (Gop != NULL) && (Gop->Mode != NULL) && (Gop->Mode->Info != NULL) &&
          (Gop->Mode->Info->HorizontalResolution == TB376FC_SAFE_FB_WIDTH) &&
          (Gop->Mode->Info->VerticalResolution == TB376FC_SAFE_FB_HEIGHT);
  ConOut = gDxeCoreST->ConOut;

  RamOk = !EFI_ERROR (gBS->LocateProtocol (&mRamGuid, NULL, (VOID **)&Ram)) &&
          OfflineRamSubset (Ram) && ((Ram->Providers & RAM_PROVIDER_CPU) != 0);
  AppOk = !EFI_ERROR (gBS->LocateProtocol (&mAppGuid, NULL, (VOID **)&App)) &&
          (App != NULL) && (App->Version == 1) && (App->Length == sizeof (*App)) &&
          (App->Pass == 1) && (App->Returned == 1) && (App->AppStatus == EFI_SUCCESS);

  mTimerCallbacks = 0;
  if (!EFI_ERROR (
        gBS->CreateEvent (
               EVT_TIMER | EVT_NOTIFY_SIGNAL,
               TPL_CALLBACK,
               Tb376fcTestTimerNotify,
               NULL,
               &TestTimerEvent
               )
        ))
  {
    if (!EFI_ERROR (gBS->SetTimer (TestTimerEvent, TimerPeriodic, 1000000ULL))) {
      TimerEventOk = TRUE;
    }
  }

  FatOk = ConnectAndVerifyPayloadDisk (
            FallbackDiag,
            &InitrdSectors,
            &FallbackSectors,
            &FsCount,
            &TomlBytes,
            Preview,
            sizeof (Preview)
            );
  FvLaunched = LaunchUniXnuFromDxeFv (&LoadStatus, &StartStatus);

  if (TimerEventOk && (mTimerCallbacks == 0)) {
    gBS->Stall (150000);
  }

  if (TestTimerEvent != NULL) {
    gBS->SetTimer (TestTimerEvent, TimerCancel, 0);
    gBS->CloseEvent (TestTimerEvent);
    TestTimerEvent = NULL;
  }

  TimerTicks = mTimerCallbacks;
  GicTimerOk = CpuOk && GicOk && TimerArchOk && WatchdogOk && MetronomeOk &&
               TimerEventOk && (TimerTicks > 0);
  UniXnuOk   = FvLaunched && !EFI_ERROR (LoadStatus) && !EFI_ERROR (StartStatus);
  GopRamOk   = GopOk && (ConOut != NULL) && RamOk && AppOk;
  AllOk      = DarwinOk && PsciOk && PluginOk && WindowOk && FallbackPolicyOk &&
               GicTimerOk && (FsCount == 1ULL) && FatOk && UniXnuOk && GopRamOk;

  if (ConOut != NULL) {
    UINT32   SpmiVer   = (SpmiDiag != NULL) ? SpmiDiag->HwVersion : 0U;
    INT32    PonApid   = (SpmiDiag != NULL) ? SpmiDiag->PonApid : -1;
    INT32    VolUpApid = (SpmiDiag != NULL) ? SpmiDiag->VolUpApid : -1;
    UINT8    PonSts    = (SpmiDiag != NULL) ? SpmiDiag->LastPonRtSts : 0U;
    UINT8    VolUpSts  = (SpmiDiag != NULL) ? SpmiDiag->LastVolUpRtSts : 0U;
    UINT8    SpmiInput = (SpmiDiag != NULL) ? SpmiDiag->InputInstalled : 0U;
    UINT32   SpmiKeys  = (SpmiDiag != NULL) ? SpmiDiag->KeyEvents : 0U;
    BOOLEAN  ExtFat      = (FallbackDiag != NULL) && FallbackDiag->ExternalInitrdIsFat;
    BOOLEAN  TrailingFat = (FallbackDiag != NULL) && FallbackDiag->TrailingPayloadInstalled;

    ConOut->SetAttribute (ConOut, EFI_TEXT_ATTR (EFI_LIGHTGRAY, EFI_BLACK));
    ConOut->ClearScreen (ConOut);
    ConsoleLine (
      ConOut,
      AllOk ? EFI_TEXT_ATTR (EFI_BLACK, EFI_CYAN) : EFI_TEXT_ATTR (EFI_WHITE, EFI_RED),
      AllOk ? " === TB376FC UEFI HIGH-DRAM 0x8C0000000 XNU + PAYLOAD DISK: ALL PASSED === "
            : " === TB376FC UEFI HIGH-DRAM 0x8C0000000 XNU + PAYLOAD DISK: CHECK FAILURE === "
      );

    Line[0] = '\0';
    AppendStr (Line, sizeof (Line), " [FDT] x0=");
    AppendHex (Line, sizeof (Line), FdtAddr, 16);
    AppendStr (Line, sizeof (Line), " totalsize=");
    AppendHex (Line, sizeof (Line), FdtTotal, 8);
    AppendStr (Line, sizeof (Line), " initrd_sectors=");
    AppendHex (Line, sizeof (Line), InitrdSectors, 8);
    ConsoleLine (ConOut, EFI_TEXT_ATTR (EFI_LIGHTCYAN, EFI_BLACK), Line);

    Line[0] = '\0';
    AppendStr (Line, sizeof (Line), " [WINDOW] ");
    AppendStr (Line, sizeof (Line), WindowOk ? "PASS base=" : "FAIL base=");
    AppendHex (Line, sizeof (Line), (WindowDiag != NULL) ? WindowDiag->Base : 0ULL, 16);
    AppendStr (Line, sizeof (Line), " len=");
    AppendHex (Line, sizeof (Line), (WindowDiag != NULL) ? WindowDiag->Length : 0ULL, 16);
    AppendStr (Line, sizeof (Line), " probe=");
    AppendStr (Line, sizeof (Line), ((WindowDiag != NULL) && WindowDiag->ProbeOk) ? "1" : "0");
    ConsoleLine (
      ConOut,
      WindowOk ? EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK) : EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK),
      Line
      );

    Line[0] = '\0';
    AppendStr (Line, sizeof (Line), " [SPMI] ver=");
    AppendHex (Line, sizeof (Line), SpmiVer, 8);
    AppendStr (Line, sizeof (Line), " pon_apid=");
    if (PonApid >= 0) {
      AppendHex (Line, sizeof (Line), (UINT32)PonApid, 4);
    } else {
      AppendStr (Line, sizeof (Line), "NONE");
    }
    AppendStr (Line, sizeof (Line), " vup_apid=");
    if (VolUpApid >= 0) {
      AppendHex (Line, sizeof (Line), (UINT32)VolUpApid, 4);
    } else {
      AppendStr (Line, sizeof (Line), "NONE");
    }
    AppendStr (Line, sizeof (Line), " pon_sts=");
    AppendHex (Line, sizeof (Line), PonSts, 2);
    AppendStr (Line, sizeof (Line), " vup_sts=");
    AppendHex (Line, sizeof (Line), VolUpSts, 2);
    AppendStr (Line, sizeof (Line), " input=");
    AppendStr (Line, sizeof (Line), (SpmiInput != 0U) ? "1" : "0");
    AppendStr (Line, sizeof (Line), " keys=");
    AppendHex (Line, sizeof (Line), SpmiKeys, (SpmiKeys > 0xFFU) ? 8U : 2U);
    ConsoleLine (
      ConOut,
      (SpmiInput != 0U) ? EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK) : EFI_TEXT_ATTR (EFI_YELLOW, EFI_BLACK),
      Line
      );

    Line[0] = '\0';
    AppendStr (Line, sizeof (Line), " [DARWIN] ");
    AppendStr (Line, sizeof (Line), DarwinOk ? "PASS rev=" : "FAIL rev=");
    AppendHex (Line, sizeof (Line), (Darwin != NULL) ? Darwin->Revision : 0U, 8);
    AppendStr (Line, sizeof (Line), " plugin=");
    AppendStr (Line, sizeof (Line), PluginOk ? "PASS" : "FAIL");
    ConsoleLine (
      ConOut,
      (DarwinOk && PluginOk) ? EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK) : EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK),
      Line
      );

    Line[0] = '\0';
    AppendStr (Line, sizeof (Line), " [PSCI] ");
    AppendStr (Line, sizeof (Line), PsciOk ? "PASS gEfiResetArchProtocolGuid" : "FAIL gEfiResetArchProtocolGuid");
    ConsoleLine (
      ConOut,
      PsciOk ? EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK) : EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK),
      Line
      );

    Line[0] = '\0';
    AppendStr (Line, sizeof (Line), " [GIC+TMR] ");
    AppendStr (Line, sizeof (Line), GicTimerOk ? "PASS GICv3+VirtTimer+Watchdog+Metronome ticks=" : "FAIL ticks=");
    AppendHex (Line, sizeof (Line), TimerTicks, 8);
    AppendStr (Line, sizeof (Line), " period=");
    AppendHex (Line, sizeof (Line), TimerPeriod, 8);
    ConsoleLine (
      ConOut,
      GicTimerOk ? EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK) : EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK),
      Line
      );

    Line[0] = '\0';
    AppendStr (Line, sizeof (Line), " [DISK] ");
    AppendStr (Line, sizeof (Line), (FallbackPolicyOk && FatOk && (FsCount == 1ULL)) ? "PASS mode=" : "FAIL mode=");
    AppendStr (Line, sizeof (Line), ExtFat ? "EXTERNAL-FAT" : (TrailingFat ? "TRAILING-FAT32" : "FALLBACK-FAT16"));
    AppendStr (Line, sizeof (Line), " fs=");
    AppendHex (Line, sizeof (Line), FsCount, 2);
    AppendStr (Line, sizeof (Line), " toml=");
    AppendHex (Line, sizeof (Line), TomlBytes, 8);
    AppendStr (Line, sizeof (Line), " fb_sec=");
    AppendHex (Line, sizeof (Line), FallbackSectors, (FallbackSectors > 0xFFFFULL) ? 8U : 4U);
    AppendStr (Line, sizeof (Line), " tag=\"");
    AppendStr (Line, sizeof (Line), Preview);
    AppendStr (Line, sizeof (Line), "\"");
    ConsoleLine (
      ConOut,
      (FallbackPolicyOk && FatOk && (FsCount == 1ULL)) ? EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK) : EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK),
      Line
      );

    Line[0] = '\0';
    AppendStr (Line, sizeof (Line), " [UNIXNU] ");
    AppendStr (Line, sizeof (Line), UniXnuOk ? "PASS LoadStatus=" : "FAIL LoadStatus=");
    AppendHex (Line, sizeof (Line), (UINT64)LoadStatus, 16);
    AppendStr (Line, sizeof (Line), " StartStatus=");
    AppendHex (Line, sizeof (Line), (UINT64)StartStatus, 16);
    ConsoleLine (
      ConOut,
      UniXnuOk ? EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK) : EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK),
      Line
      );

    Line[0] = '\0';
    AppendStr (Line, sizeof (Line), " [GOP+RAM] ");
    AppendStr (Line, sizeof (Line), GopRamOk ? "PASS 3504x1590 " : "FAIL ");
    AppendStr (Line, sizeof (Line), "providers=");
    AppendHex (Line, sizeof (Line), Ram != NULL ? Ram->Providers : 0, 2);
    AppendStr (Line, sizeof (Line), " services=");
    AppendHex (Line, sizeof (Line), Ram != NULL ? Ram->Services : 0, 2);
    AppendStr (Line, sizeof (Line), " app=");
    AppendStr (Line, sizeof (Line), AppOk ? "PASS" : "FAIL");
    ConsoleLine (
      ConOut,
      GopRamOk ? EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK) : EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK),
      Line
      );

    ConsoleLine (
      ConOut,
      EFI_TEXT_ATTR (EFI_YELLOW, EFI_BLACK),
      " UEFI firmware summary: High-DRAM 0x8c0000000 (1 GiB XNU + 3.5 GiB BS) + Payload Disk ready."
      );
  }

  if (Gop != NULL) {
    Banner.Blue     = AllOk ? 0xFF : 0x00;
    Banner.Green    = AllOk ? 0xFF : 0x00;
    Banner.Red      = AllOk ? 0x00 : 0xFF;
    Banner.Reserved = 0;
    Gop->Blt (Gop, &Banner, EfiBltVideoFill, 0, 0, 32, 460, 640, 48, 0);
  }

  Tb376fcStageMarker (
    (volatile UINT8 *)(UINTN)TB376FC_RAW_FB_BASE,
    AllOk ? 0x00FFFF : 0xFF0000
    );
  __asm__ volatile ("dsb sy" ::: "memory");
}

VOID EFIAPI
_ModuleEntryPoint (
  VOID  *HobStart
  )
{
  gHobList = HobStart;
  Tb376fcStageMarker ((volatile UINT8 *)(UINTN)TB376FC_RAW_FB_BASE, 0xFF00FF);
  InitializeCpuExceptionHandlers (NULL);
  ProcessModuleEntryPointList (HobStart);
  CpuDeadLoop ();
}

VOID EFIAPI
EfiMain (
  VOID  *HobStart
  )
{
  _ModuleEntryPoint (HobStart);
}
