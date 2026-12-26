/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "OfflineApp.h"
#include <Library/BaseMemoryLib.h>
STATIC EFI_GUID mOfflineFv = TB376FC_OFFLINE_FV_GUID;
STATIC EFI_GUID mOfflineFile = TB376FC_OFFLINE_APP_GUID;
STATIC BOOLEAN Node (CONST EFI_DEVICE_PATH_PROTOCOL *P, UINT8 T, UINT8 S, UINTN L)
{
  return P != NULL && P->Type == T && P->SubType == S &&
         ((UINTN)P->Length[0] | ((UINTN)P->Length[1] << 8)) == L;
}
STATIC BOOLEAN End (CONST EFI_DEVICE_PATH_PROTOCOL *P)
{
  return Node (P, END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, sizeof (*P));
}
/* Protocol device paths are trusted to be valid allocated buffers; the UEFI
   protocol has no buffer-size field. Only one exact FV-name node is accepted. */
BOOLEAN OfflineVolumePath (CONST EFI_DEVICE_PATH_PROTOCOL *P)
{
  return Node (P, MEDIA_DEVICE_PATH, MEDIA_PIWG_FW_VOL_DP, sizeof (MEDIA_FW_VOL_DEVICE_PATH)) &&
    CompareMem (&((CONST MEDIA_FW_VOL_DEVICE_PATH *)P)->FvName, &mOfflineFv, sizeof (EFI_GUID)) == 0 &&
    End ((CONST EFI_DEVICE_PATH_PROTOCOL *)((CONST UINT8 *)P + sizeof (MEDIA_FW_VOL_DEVICE_PATH)));
}
BOOLEAN OfflineFilePath (CONST EFI_DEVICE_PATH_PROTOCOL *P)
{
  return Node (P, MEDIA_DEVICE_PATH, MEDIA_PIWG_FW_FILE_DP, sizeof (MEDIA_FW_VOL_FILEPATH_DEVICE_PATH)) &&
    CompareMem (&((CONST MEDIA_FW_VOL_FILEPATH_DEVICE_PATH *)P)->FvFileName, &mOfflineFile, sizeof (EFI_GUID)) == 0 &&
    End ((CONST EFI_DEVICE_PATH_PROTOCOL *)((CONST UINT8 *)P + sizeof (MEDIA_FW_VOL_FILEPATH_DEVICE_PATH)));
}
BOOLEAN OfflineRamSubset (CONST TB376FC_RAM_SERVICE_RESULT *R)
{
  return R != NULL && R->Version == TB376FC_RAM_RESULT_VERSION && R->Length == sizeof (*R) &&
    R->Completed == 1 && R->Status == EFI_SUCCESS && R->CleanupStatus == EFI_SUCCESS &&
    (R->Providers & RAM_PROVIDER_REQUIRED) == RAM_PROVIDER_REQUIRED &&
    (R->Services & RAM_SERVICE_REQUIRED) == RAM_SERVICE_REQUIRED;
}
