/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef TB376FC_OFFLINE_APP_H
#define TB376FC_OFFLINE_APP_H
#include <Uefi.h>
#include <Protocol/DevicePath.h>
#include "RamServiceResult.h"
#define TB376FC_OFFLINE_APP_GUID { 0x067f391a, 0x82e5, 0x4cb6, {0xa9,0x72,0x37,0x6f,0xc0,0x01,0x00,0x01} }
#define TB376FC_OFFLINE_RESULT_GUID { 0x067f391a, 0x82e5, 0x4cb6, {0xa9,0x72,0x37,0x6f,0xc0,0x01,0x00,0x02} }
#define TB376FC_OFFLINE_FV_GUID { 0xc32561be, 0x6dc8, 0x494f, {0xa7,0x23,0xe9,0xdb,0x1c,0xfa,0x07,0x7d} }
#define OFFLINE_ARCH_ALL ((1U << 13) - 1)
typedef struct {
  UINT32 Version;
  UINT32 Length;
  UINT32 Attempted;
  UINT32 Entry;
  UINT32 Pass;
  UINT32 Returned;
  UINT32 RamSubset;
  UINT32 FullReady;
  UINT32 ArchPresent;
  EFI_STATUS LoadStatus;
  EFI_STATUS AppStatus;
  EFI_STATUS StartStatus;
  EFI_STATUS CleanupStatus;
  EFI_HANDLE Parent;
  EFI_HANDLE Child;
  EFI_HANDLE Volume;
  EFI_SYSTEM_TABLE *Table;
} TB376FC_OFFLINE_RESULT;
BOOLEAN OfflineVolumePath (CONST EFI_DEVICE_PATH_PROTOCOL *Path);
BOOLEAN OfflineFilePath (CONST EFI_DEVICE_PATH_PROTOCOL *Path);
BOOLEAN OfflineRamSubset (CONST TB376FC_RAM_SERVICE_RESULT *Result);
EFI_STATUS EFIAPI OfflineAppEntry (EFI_HANDLE Image, EFI_SYSTEM_TABLE *Table);
EFI_STATUS EFIAPI OfflineLauncherEntry (EFI_HANDLE Image, EFI_SYSTEM_TABLE *Table);
#endif
