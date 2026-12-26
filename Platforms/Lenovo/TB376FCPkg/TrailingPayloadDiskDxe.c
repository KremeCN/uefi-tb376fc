/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/FdtLib.h>
#include <Library/HobLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>
#include "TrailingPayloadDiskDxe.h"

#define TB376FC_FAT_SECTOR_SIZE  512U

STATIC_ASSERT (
  sizeof (TB376FC_TRAILING_PAYLOAD_HEADER) == 32U,
  "Stage-6 trailing payload header must be 32 bytes"
  );
STATIC_ASSERT (
  sizeof (TB376FC_STAGE6_FALLBACK_DIAG) == 40U,
  "Unexpected Stage-6 fallback diagnostic struct size"
  );

STATIC CONST CHAR8  mTrailingPayloadTag[TB376FC_TRAILING_PAYLOAD_TAG_BYTES] = {
  'T', 'B', '3', '7', '6', 'F', 'C', 'P',
  'A', 'Y', 'L', 'O', 'A', 'D', '1', '\0'
};

STATIC EFI_GUID  mEntryArgHobGuid = {
  0xdaee82e6, 0x8090, 0x4e72, { 0xbf, 0xb9, 0x78, 0xc1, 0x3c, 0xd4, 0xe3, 0x59 }
};

STATIC EFI_GUID                      mStage6FallbackDiagGuid = TB376FC_STAGE6_FALLBACK_DIAG_GUID;
STATIC TB376FC_STAGE6_FALLBACK_DIAG  mStage6FallbackDiag     = {
  0ULL,
  0ULL,
  FALSE,
  FALSE,
  FALSE,
  FALSE,
  FALSE,
  { 0U, 0U, 0U },
  0ULL,
  0ULL
};

#pragma pack(1)
typedef struct {
  VENDOR_DEVICE_PATH          Vendor;
  EFI_DEVICE_PATH_PROTOCOL    End;
} TB376FC_STAGE6_FALLBACK_DEVICE_PATH;
#pragma pack()

STATIC_ASSERT (
  sizeof (TB376FC_STAGE6_FALLBACK_DEVICE_PATH) == 24U,
  "Unexpected Stage-6 embedded fallback FAT device path size"
  );

STATIC TB376FC_STAGE6_FALLBACK_DEVICE_PATH  mStage6FallbackDevicePath = {
  {
    {
      HARDWARE_DEVICE_PATH,
      HW_VENDOR_DP,
      {
        (UINT8)sizeof (VENDOR_DEVICE_PATH),
        (UINT8)(sizeof (VENDOR_DEVICE_PATH) >> 8)
      }
    },
    TB376FC_STAGE6_FALLBACK_DP_GUID
  },
  {
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    {
      (UINT8)sizeof (EFI_DEVICE_PATH_PROTOCOL),
      0
    }
  }
};

STATIC UINT8               *mStage6FallbackBase = NULL;
STATIC EFI_BLOCK_IO_MEDIA  mStage6FallbackMedia;

STATIC
UINT64
ReadFdtCells (
  IN CONST VOID  *Data,
  IN UINT32      Cells
  )
{
  if (Cells == 2U) {
    return Fdt64ToCpu (ReadUnaligned64 (Data));
  }

  return (UINT64)Fdt32ToCpu (ReadUnaligned32 (Data));
}

BOOLEAN
EFIAPI
Tb376fcHasBootSectorSignature (
  IN CONST UINT8  *Sector
  )
{
  if (Sector == NULL) {
    return FALSE;
  }

  return (BOOLEAN)((Sector[510] == 0x55U) && (Sector[511] == 0xAAU));
}

BOOLEAN
EFIAPI
Tb376fcIsFatBootSector (
  IN CONST UINT8  *Sector
  )
{
  if (!Tb376fcHasBootSectorSignature (Sector)) {
    return FALSE;
  }

  if ((CompareMem (Sector + 54, "FAT", 3) == 0) ||
      (CompareMem (Sector + 82, "FAT32", 5) == 0))
  {
    return TRUE;
  }

  return FALSE;
}

STATIC
BOOLEAN
InspectTrailingPayloadHob (
  OUT UINT64  *OutFatBase,
  OUT UINT64  *OutFatBytes
  )
{
  EFI_PEI_HOB_POINTERS         Hob;
  EFI_HOB_RESOURCE_DESCRIPTOR  *Res;
  UINT64                       HobStart;
  UINT64                       HobEnd;
  UINT64                       Page;
  UINT64                       FatBase;
  UINT64                       FatBytes;

  *OutFatBase  = 0ULL;
  *OutFatBytes = 0ULL;

  Hob.Raw = GetHobList ();
  if (Hob.Raw == NULL) {
    return FALSE;
  }

  while (!END_OF_HOB_LIST (Hob)) {
    if (GET_HOB_TYPE (Hob) == EFI_HOB_TYPE_RESOURCE_DESCRIPTOR) {
      Res = Hob.ResourceDescriptor;
      if ((Res->ResourceType == EFI_RESOURCE_MEMORY_RESERVED) &&
          (Res->PhysicalStart != 0ULL) &&
          (Res->ResourceLength >= EFI_PAGE_SIZE) &&
          (Res->PhysicalStart <= (MAX_UINT64 - Res->ResourceLength)) &&
          (Res->PhysicalStart <= (MAX_UINT64 - (EFI_PAGE_SIZE - 1ULL))))
      {
        HobStart = Res->PhysicalStart;
        HobEnd   = HobStart + Res->ResourceLength;
        for (Page = ALIGN_VALUE (HobStart, (UINT64)EFI_PAGE_SIZE);
             Page <= (HobEnd - sizeof (TB376FC_TRAILING_PAYLOAD_HEADER));
             Page += EFI_PAGE_SIZE)
        {
          if (CompareMem ((CONST VOID *)(UINTN)Page, mTrailingPayloadTag, TB376FC_TRAILING_PAYLOAD_TAG_BYTES) != 0) {
            continue;
          }

          FatBase  = ReadUnaligned64 ((CONST UINT64 *)(UINTN)(Page + 16U));
          FatBytes = ReadUnaligned64 ((CONST UINT64 *)(UINTN)(Page + 24U));
          if ((FatBytes < TB376FC_FAT_SECTOR_SIZE) ||
              ((FatBytes & (TB376FC_FAT_SECTOR_SIZE - 1ULL)) != 0ULL) ||
              (FatBase < (Page + sizeof (TB376FC_TRAILING_PAYLOAD_HEADER))) ||
              ((FatBase & 7ULL) != 0ULL) ||
              (FatBase > HobEnd) ||
              (FatBytes > (HobEnd - FatBase)) ||
              (FatBase > (UINT64)MAX_UINTN) ||
              (FatBytes > ((UINT64)MAX_UINTN - FatBase)))
          {
            continue;
          }

          if (!Tb376fcIsFatBootSector ((CONST UINT8 *)(UINTN)FatBase)) {
            continue;
          }

          *OutFatBase  = FatBase;
          *OutFatBytes = FatBytes;
          return TRUE;
        }
      }
    }

    Hob.Raw = GET_NEXT_HOB (Hob);
  }

  return FALSE;
}

STATIC
VOID
InspectExternalInitrd (
  OUT UINT64   *OutStart,
  OUT UINT64   *OutEnd,
  OUT BOOLEAN  *OutPresent,
  OUT BOOLEAN  *OutIsFat
  )
{
  EFI_HOB_GUID_TYPE  *Hob;
  UINT64             Dtb;
  CONST VOID         *Fdt;
  INT32              Chosen;
  CONST VOID         *StartProp;
  CONST VOID         *EndProp;
  INT32              StartLength;
  INT32              EndLength;
  UINT64             Start;
  UINT64             End;

  *OutStart   = 0ULL;
  *OutEnd     = 0ULL;
  *OutPresent = FALSE;
  *OutIsFat   = FALSE;

  Hob = GetFirstGuidHob (&mEntryArgHobGuid);
  if ((Hob == NULL) || (GET_GUID_HOB_DATA_SIZE (Hob) < sizeof (UINT64))) {
    return;
  }

  Dtb = ReadUnaligned64 ((CONST UINT64 *)GET_GUID_HOB_DATA (Hob));
  if ((Dtb == 0ULL) || ((Dtb & 3ULL) != 0ULL)) {
    return;
  }

  Fdt = (CONST VOID *)(UINTN)Dtb;
  if (FdtCheckHeader ((VOID *)(UINTN)Dtb) != 0) {
    return;
  }

  Chosen = FdtPathOffset (Fdt, "/chosen");
  if (Chosen < 0) {
    return;
  }

  StartProp = FdtGetProp (Fdt, Chosen, "linux,initrd-start", &StartLength);
  EndProp   = FdtGetProp (Fdt, Chosen, "linux,initrd-end", &EndLength);
  if ((StartProp == NULL) || (EndProp == NULL) ||
      ((StartLength != 4) && (StartLength != 8)) ||
      ((EndLength != 4) && (EndLength != 8)))
  {
    return;
  }

  Start = ReadFdtCells (StartProp, (UINT32)(StartLength / 4));
  End   = ReadFdtCells (EndProp, (UINT32)(EndLength / 4));
  if ((Start == 0ULL) || (End <= Start)) {
    return;
  }

  *OutStart   = Start;
  *OutEnd     = End;
  *OutPresent = TRUE;

  if ((End - Start) >= TB376FC_FAT_SECTOR_SIZE) {
    *OutIsFat = Tb376fcIsFatBootSector ((CONST UINT8 *)(UINTN)Start);
  }
}

STATIC
EFI_STATUS
EFIAPI
Stage6FallbackBlockReset (
  IN EFI_BLOCK_IO_PROTOCOL  *This,
  IN BOOLEAN                ExtendedVerification
  )
{
  (VOID)ExtendedVerification;
  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
Stage6FallbackBlockRead (
  IN  EFI_BLOCK_IO_PROTOCOL  *This,
  IN  UINT32                 MediaId,
  IN  EFI_LBA                Lba,
  IN  UINTN                  BufferSize,
  OUT VOID                   *Buffer
  )
{
  UINTN  Blocks;

  if ((This == NULL) || (Buffer == NULL) || (mStage6FallbackBase == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  if (MediaId != mStage6FallbackMedia.MediaId) {
    return EFI_MEDIA_CHANGED;
  }

  if ((BufferSize % TB376FC_FAT_SECTOR_SIZE) != 0U) {
    return EFI_BAD_BUFFER_SIZE;
  }

  if (BufferSize == 0U) {
    return EFI_SUCCESS;
  }

  Blocks = BufferSize / TB376FC_FAT_SECTOR_SIZE;
  if ((Lba > mStage6FallbackMedia.LastBlock) ||
      (Blocks > (UINTN)(mStage6FallbackMedia.LastBlock + 1ULL - Lba)))
  {
    return EFI_INVALID_PARAMETER;
  }

  CopyMem (
    Buffer,
    mStage6FallbackBase + (UINTN)Lba * TB376FC_FAT_SECTOR_SIZE,
    BufferSize
    );
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
Stage6FallbackBlockWrite (
  IN EFI_BLOCK_IO_PROTOCOL  *This,
  IN UINT32                 MediaId,
  IN EFI_LBA                Lba,
  IN UINTN                  BufferSize,
  IN VOID                   *Buffer
  )
{
  (VOID)This;
  (VOID)MediaId;
  (VOID)Lba;
  (VOID)BufferSize;
  (VOID)Buffer;
  return EFI_WRITE_PROTECTED;
}

STATIC
EFI_STATUS
EFIAPI
Stage6FallbackBlockFlush (
  IN EFI_BLOCK_IO_PROTOCOL  *This
  )
{
  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  return EFI_SUCCESS;
}

STATIC EFI_BLOCK_IO_PROTOCOL  mStage6FallbackBlockIo = {
  EFI_BLOCK_IO_PROTOCOL_REVISION,
  &mStage6FallbackMedia,
  Stage6FallbackBlockReset,
  Stage6FallbackBlockRead,
  Stage6FallbackBlockWrite,
  Stage6FallbackBlockFlush
};

STATIC
EFI_STATUS
PublishStage6BlockIo (
  IN UINT8   *Base,
  IN UINT64  TotalSectors
  )
{
  EFI_HANDLE  DiskHandle = NULL;
  EFI_STATUS  Status;

  if ((Base == NULL) || (TotalSectors == 0ULL)) {
    return EFI_INVALID_PARAMETER;
  }

  mStage6FallbackBase                   = Base;
  mStage6FallbackMedia.MediaId          = 1U;
  mStage6FallbackMedia.RemovableMedia   = FALSE;
  mStage6FallbackMedia.MediaPresent     = TRUE;
  mStage6FallbackMedia.LogicalPartition = FALSE;
  mStage6FallbackMedia.ReadOnly         = TRUE;
  mStage6FallbackMedia.WriteCaching     = FALSE;
  mStage6FallbackMedia.BlockSize        = TB376FC_FAT_SECTOR_SIZE;
  mStage6FallbackMedia.IoAlign          = 1U;
  mStage6FallbackMedia.LastBlock        = TotalSectors - 1ULL;

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &DiskHandle,
                  &gEfiDevicePathProtocolGuid,
                  &mStage6FallbackDevicePath,
                  &gEfiBlockIoProtocolGuid,
                  &mStage6FallbackBlockIo,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    mStage6FallbackBase = NULL;
  }

  return Status;
}

EFI_STATUS
EFIAPI
Stage6FallbackDiskDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  UINT64      TrailingBase  = 0ULL;
  UINT64      TrailingBytes = 0ULL;
  EFI_HANDLE  DiagHandle    = NULL;

  (VOID)ImageHandle;
  (VOID)SystemTable;

  if (gBS == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  InspectExternalInitrd (
    &mStage6FallbackDiag.InitrdStart,
    &mStage6FallbackDiag.InitrdEnd,
    &mStage6FallbackDiag.ExternalInitrdPresent,
    &mStage6FallbackDiag.ExternalInitrdIsFat
    );
  mStage6FallbackDiag.FallbackInstalled        = FALSE;
  mStage6FallbackDiag.TrailingPayloadPresent   = FALSE;
  mStage6FallbackDiag.TrailingPayloadInstalled = FALSE;
  mStage6FallbackDiag.TrailingPayloadBase      = 0ULL;
  mStage6FallbackDiag.TrailingPayloadBytes     = 0ULL;

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &DiagHandle,
                  &mStage6FallbackDiagGuid,
                  &mStage6FallbackDiag,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  /*
   * Priority 1: External /chosen initrd is already a FAT16/FAT32 volume:
   * step aside so UniXNURamDiskDxe is the sole SimpleFileSystem volume.
   */
  if (mStage6FallbackDiag.ExternalInitrdIsFat) {
    return EFI_SUCCESS;
  }

  /*
   * Priority 2: Trailing zero-copy FAT16/FAT32 slice inside an
   * EFI_RESOURCE_MEMORY_RESERVED HOB tagged with "TB376FCPAYLOAD1\0".
   */
  if (InspectTrailingPayloadHob (&TrailingBase, &TrailingBytes)) {
    mStage6FallbackDiag.TrailingPayloadPresent = TRUE;
    mStage6FallbackDiag.TrailingPayloadBase    = TrailingBase;
    mStage6FallbackDiag.TrailingPayloadBytes   = TrailingBytes;

    Status = PublishStage6BlockIo (
               (UINT8 *)(UINTN)TrailingBase,
               TrailingBytes >> 9U
               );
    if (EFI_ERROR (Status)) {
      return Status;
    }

    mStage6FallbackDiag.FallbackInstalled        = TRUE;
    mStage6FallbackDiag.TrailingPayloadInstalled = TRUE;
    return EFI_SUCCESS;
  }

  return EFI_SUCCESS;
}
