/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef TB376FC_STAGE6_FALLBACK_DISK_DXE_H_
#define TB376FC_STAGE6_FALLBACK_DISK_DXE_H_

#include <PiDxe.h>

#define TB376FC_STAGE6_FALLBACK_DP_GUID \
  { 0x067f391a, 0x82e5, 0x4cb6, { 0xa9, 0x72, 0x37, 0x6f, 0xc0, 0x01, 0x00, 0x64 } }

#define TB376FC_STAGE6_FALLBACK_DIAG_GUID \
  { 0x067f391a, 0x82e5, 0x4cb6, { 0xa9, 0x72, 0x37, 0x6f, 0xc0, 0x01, 0x00, 0x62 } }

#define TB376FC_TRAILING_PAYLOAD_TAG_BYTES  16U

#pragma pack(1)
typedef struct {
  CHAR8     Tag[TB376FC_TRAILING_PAYLOAD_TAG_BYTES];
  UINT64    FatPhysBase;
  UINT64    FatByteSize;
} TB376FC_TRAILING_PAYLOAD_HEADER;
#pragma pack()

typedef struct {
  UINT64     InitrdStart;
  UINT64     InitrdEnd;
  BOOLEAN    ExternalInitrdPresent;
  BOOLEAN    ExternalInitrdIsFat;
  BOOLEAN    FallbackInstalled;
  BOOLEAN    TrailingPayloadPresent;
  BOOLEAN    TrailingPayloadInstalled;
  UINT8      Reserved[3];
  UINT64     TrailingPayloadBase;
  UINT64     TrailingPayloadBytes;
} TB376FC_STAGE6_FALLBACK_DIAG;

BOOLEAN
EFIAPI
Tb376fcIsFatBootSector (
  IN CONST UINT8  *Sector
  );

BOOLEAN
EFIAPI
Tb376fcHasBootSectorSignature (
  IN CONST UINT8  *Sector
  );

EFI_STATUS
EFIAPI
Stage6FallbackDiskDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  );

#endif
