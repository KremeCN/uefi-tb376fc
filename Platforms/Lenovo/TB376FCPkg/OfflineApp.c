/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "OfflineApp.h"
#include <Protocol/LoadedImage.h>
#include <Library/UefiBootServicesTableLib.h>
STATIC EFI_GUID mAppResultGuid = TB376FC_OFFLINE_RESULT_GUID;
STATIC EFI_GUID mRamResultGuid = TB376FC_RAM_SERVICE_RESULT_GUID;
EFI_STATUS EFIAPI OfflineAppEntry (EFI_HANDLE Image, EFI_SYSTEM_TABLE *Table)
{
  TB376FC_OFFLINE_RESULT *R = NULL;
  TB376FC_RAM_SERVICE_RESULT *Ram = NULL;
  EFI_LOADED_IMAGE_PROTOCOL *Loaded = NULL;
  EFI_STATUS Status;
  UINT32 Crc = 0;
  if (Image == NULL || Table == NULL || Table->Hdr.Signature != EFI_SYSTEM_TABLE_SIGNATURE ||
      Table->BootServices == NULL || Table->BootServices != gBS ||
      gBS->Hdr.Signature != EFI_BOOT_SERVICES_SIGNATURE) return EFI_INVALID_PARAMETER;
  Status = gBS->LocateProtocol (&mAppResultGuid, NULL, (VOID **)&R);
  if (EFI_ERROR (Status)) return Status;
  if (R == NULL || R->Version != 1 || R->Length != sizeof (*R) || R->Attempted != 1 ||
      R->Child != Image || R->Table != Table || R->Entry != 0) return EFI_ACCESS_DENIED;
  R->Entry = 1;
  Status = gBS->HandleProtocol (Image, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  if (!EFI_ERROR (Status) && (Loaded == NULL || Loaded->Revision != EFI_LOADED_IMAGE_PROTOCOL_REVISION ||
      Loaded->ParentHandle != R->Parent || Loaded->SystemTable != Table ||
      Loaded->DeviceHandle != R->Volume || Loaded->ImageBase == NULL || Loaded->ImageSize == 0 ||
      Loaded->ImageCodeType != EfiLoaderCode || Loaded->ImageDataType != EfiLoaderData ||
      !OfflineFilePath (Loaded->FilePath))) Status = EFI_COMPROMISED_DATA;
  if (!EFI_ERROR (Status)) {
    Status = gBS->CalculateCrc32 ("123456789", 9, &Crc);
    if (!EFI_ERROR (Status) && Crc != 0xcbf43926) Status = EFI_COMPROMISED_DATA;
  }
  if (!EFI_ERROR (Status)) {
    Status = gBS->LocateProtocol (&mRamResultGuid, NULL, (VOID **)&Ram);
    R->RamSubset = !EFI_ERROR (Status) && OfflineRamSubset (Ram);
    if (!R->RamSubset) Status = EFI_NOT_READY;
  }
  R->AppStatus = Status;
  R->Pass = Status == EFI_SUCCESS;
  /* FullReady deliberately remains zero: protocol presence is not a functional
     test of all UEFI services, interrupt delivery, or platform runtime support. */
  return Status;
}
