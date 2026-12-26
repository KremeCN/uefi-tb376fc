/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiDxe.h>
#include "OfflineApp.h"
#include <Protocol/LoadedImage.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/Security.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/BaseMemoryLib.h>
STATIC TB376FC_OFFLINE_RESULT mLaunchResult;
STATIC EFI_GUID mLaunchGuid = TB376FC_OFFLINE_RESULT_GUID;
STATIC EFI_GUID mLaunchRamGuid = TB376FC_RAM_SERVICE_RESULT_GUID;
EFI_STATUS EFIAPI OfflineLauncherEntry (EFI_HANDLE Image, EFI_SYSTEM_TABLE *Table)
{
  EFI_STATUS Status;
  TB376FC_RAM_SERVICE_RESULT *Ram = NULL;
  EFI_HANDLE ResultHandle = NULL;
  EFI_LOADED_IMAGE_PROTOCOL *Parent = NULL;
  EFI_FIRMWARE_VOLUME2_PROTOCOL *Fv = NULL;
  EFI_SECURITY_ARCH_PROTOCOL *Security = NULL;
  EFI_DEVICE_PATH_PROTOCOL *VolumePath = NULL;
  struct {
    MEDIA_FW_VOL_DEVICE_PATH Volume;
    MEDIA_FW_VOL_FILEPATH_DEVICE_PATH File;
    EFI_DEVICE_PATH_PROTOCOL End;
  } Path;
  EFI_GUID FileGuid = TB376FC_OFFLINE_APP_GUID;
  if (mLaunchResult.Attempted != 0) return EFI_ALREADY_STARTED;
  if (Image == NULL || Table == NULL || Table->BootServices != gBS || gBS == NULL ||
      Table->Hdr.Signature != EFI_SYSTEM_TABLE_SIGNATURE ||
      gBS->Hdr.Signature != EFI_BOOT_SERVICES_SIGNATURE) return EFI_INVALID_PARAMETER;
  mLaunchResult.Version = 1;
  mLaunchResult.Length = sizeof (mLaunchResult);
  mLaunchResult.Attempted = 1;
  mLaunchResult.Parent = Image;
  mLaunchResult.Table = Table;
  mLaunchResult.LoadStatus = EFI_NOT_READY;
  mLaunchResult.AppStatus = EFI_NOT_READY;
  mLaunchResult.StartStatus = EFI_NOT_READY;
  Status = gBS->InstallProtocolInterface (&ResultHandle, &mLaunchGuid, EFI_NATIVE_INTERFACE, &mLaunchResult);
  if (EFI_ERROR (Status)) return Status;
  Status = gBS->HandleProtocol (Image, &gEfiLoadedImageProtocolGuid, (VOID **)&Parent);
  if (EFI_ERROR (Status)) goto Done;
  if (Parent == NULL || Parent->SystemTable != Table || Parent->DeviceHandle == NULL) {
    Status = EFI_COMPROMISED_DATA;
    goto Done;
  }
  mLaunchResult.Volume = Parent->DeviceHandle;
  Status = gBS->HandleProtocol (Parent->DeviceHandle, &gEfiFirmwareVolume2ProtocolGuid, (VOID **)&Fv);
  if (EFI_ERROR (Status)) goto Done;
  Status = gBS->HandleProtocol (Parent->DeviceHandle, &gEfiDevicePathProtocolGuid, (VOID **)&VolumePath);
  if (EFI_ERROR (Status)) goto Done;
  if (Fv == NULL || !OfflineVolumePath (VolumePath)) {
    Status = EFI_SECURITY_VIOLATION;
    goto Done;
  }
  Status = gBS->LocateProtocol (&gEfiSecurityArchProtocolGuid, NULL, (VOID **)&Security);
  if (EFI_ERROR (Status)) goto Done;
  if (Security == NULL || Security->FileAuthenticationState == NULL) {
    Status = EFI_NOT_READY;
    goto Done;
  }
  /* DEPEX orders publication, not success. At normal dispatcher TPL the
     witness entry and its synchronous provider callback have returned. */
  Status = gBS->LocateProtocol (&mLaunchRamGuid, NULL, (VOID **)&Ram);
  if (EFI_ERROR (Status)) goto Done;
  if (!OfflineRamSubset (Ram)) {
    Status = EFI_NOT_READY;
    if (Ram != NULL && Ram->Version == TB376FC_RAM_RESULT_VERSION &&
        Ram->Length == sizeof (*Ram) && Ram->Completed == 1 && EFI_ERROR (Ram->Status)) {
      Status = Ram->Status;
    }
    goto Done;
  }
  mLaunchResult.RamSubset = 1;
  CopyMem (&Path.Volume, VolumePath, sizeof (Path.Volume));
  Path.File.Header.Type = MEDIA_DEVICE_PATH;
  Path.File.Header.SubType = MEDIA_PIWG_FW_FILE_DP;
  Path.File.Header.Length[0] = sizeof (Path.File);
  Path.File.Header.Length[1] = 0;
  CopyMem (&Path.File.FvFileName, &FileGuid, sizeof (FileGuid));
  Path.End.Type = END_DEVICE_PATH_TYPE;
  Path.End.SubType = END_ENTIRE_DEVICE_PATH_SUBTYPE;
  Path.End.Length[0] = sizeof (Path.End);
  Path.End.Length[1] = 0;
  Status = gBS->LoadImage (FALSE, Image, &Path.Volume.Header, NULL, 0, &mLaunchResult.Child);
  mLaunchResult.LoadStatus = Status;
  if (EFI_ERROR (Status)) {
    /* SECURITY_VIOLATION can return a loaded but unstartable image. */
    if (mLaunchResult.Child != NULL) mLaunchResult.CleanupStatus = gBS->UnloadImage (mLaunchResult.Child);
    return EFI_SUCCESS;
  }
  mLaunchResult.StartStatus = gBS->StartImage (mLaunchResult.Child, NULL, NULL);
  mLaunchResult.Returned = 1;
  /* Core unloads applications on return. Never dereference Child afterwards.
     If entry was not reached, StartImage may have failed before CoreExit. */
  if (!mLaunchResult.Entry) mLaunchResult.CleanupStatus = gBS->UnloadImage (mLaunchResult.Child);
  return EFI_SUCCESS;
Done:
  mLaunchResult.LoadStatus = Status;
  /* The published diagnostic is driver-owned and must survive a blocked run. */
  return EFI_SUCCESS;
}
