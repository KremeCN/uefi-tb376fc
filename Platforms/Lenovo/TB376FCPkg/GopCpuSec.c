/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiPei.h>
#include <Pi/PiFirmwareVolume.h>
#include <Library/ArmLib.h>
#include <Library/ArmMmuLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/HobLib.h>
#include <Library/PrePiHobListPointerLib.h>
#include <Library/PrePiLib.h>
#include "MinimalDxeLayout.h"
#include "BootMarker.h"
#include "SafeDisplay.h"

typedef MD_SEC_CONTEXT_V2 SEC_CONTEXT;
extern CONST UINT8 MinimalSecVectors[];

/* Called on the bootstrap-checked private stack before changing VBAR or HOBs. */
UINT64 EFIAPI
MinimalSecValidateEntry (CONST SEC_CONTEXT *Input)
{
  MD_LAYOUT L;
  if (!md_sec_layout_v2 (Input, (UINTN)Input, (UINTN)MinimalSecValidateEntry,
                        (UINTN)MinimalSecVectors, 56, &L)) return 1;
  return (Input->Flags & MD_SEC_CHECKPOINT) ? 2 : 0;
}

typedef struct {
  UINT64 Stage, Status, ImageBase, ImageSize;
} SEC_TRACE;

STATIC EFI_GUID mTraceGuid = {
  0xbdb927da, 0x343f, 0x4d6a, { 0x95, 0x26, 0xb3, 0xe7, 0xbb, 0x21, 0xed, 0x7b }
};
/* Mu-Silicium / UniXNURamDiskDxe FDT handoff HOB GUID. */
STATIC EFI_GUID mEntryArgHobGuid = {
  0xdaee82e6, 0x8090, 0x4e72, { 0xbf, 0xb9, 0x78, 0xc1, 0x3c, 0xd4, 0xe3, 0x59 }
};

VOID EFIAPI ProcessLibraryConstructorList (VOID);

STATIC BOOLEAN
RangeDisjointDisplay (MD_RANGE R)
{
  if (R.size == 0) {
    return R.base == 0;
  }
  if (((R.base | R.size) & 4095ULL) != 0) {
    return FALSE;
  }
  return !(R.base < (TB376FC_SAFE_FB_MAP_BASE + TB376FC_SAFE_FB_MAP_SIZE) &&
           TB376FC_RAW_FB_BASE < (R.base + R.size));
}

VOID EFIAPI
MinimalSecMain (CONST SEC_CONTEXT *Input)
{
  SEC_CONTEXT Extended;
  MD_SEC_CONTEXT C;
  MD_LAYOUT L;
  EFI_FIRMWARE_VOLUME_HEADER *Header;
  EFI_HOB_HANDOFF_INFO_TABLE *Hob;
  /* Image + 16 top-left marker pages + safe GOP window + FDT + optional Initrd + terminator */
  ARM_MEMORY_REGION_DESCRIPTOR Map[22];
  UINTN MapIdx;
  UINTN Row;
  VOID *Table;
  UINTN TableSize;
  EFI_STATUS Status;
  volatile SEC_TRACE *T;
  UINT64 FdtBase;

  CopyMem (&Extended, Input, sizeof (Extended));
  C = Extended.Legacy;
  if (!md_sec_layout_v2 (&Extended, (UINTN)Input, (UINTN)MinimalSecMain,
                         (UINTN)MinimalSecVectors, sizeof (*Header), &L) ||
      Extended.Flags != 0) return;
  if (!RangeDisjointDisplay (L.image) ||
      Extended.Fdt.size == 0 || !RangeDisjointDisplay (Extended.Fdt) ||
      !RangeDisjointDisplay (Extended.Initrd)) return;

  Header = (VOID *)(UINTN)C.FvBase;
  if (Header->Signature != EFI_FVH_SIGNATURE || Header->FvLength > C.FvSize ||
      Header->FvLength < sizeof (*Header) || Header->HeaderLength < sizeof (*Header) ||
      Header->HeaderLength > Header->FvLength) return;

  T = (volatile SEC_TRACE *)(UINTN)C.Trace;
  T->Stage = 1; T->Status = 0; T->ImageBase = C.ImageBase; T->ImageSize = C.ImageSize;
  Tb376fcStageMarker ((volatile UINT8 *)(UINTN)TB376FC_RAW_FB_BASE, 0x00FF00);

  Hob = HobConstructor ((VOID *)(UINTN)L.free_memory.base, (UINTN)L.free_memory.size,
                        (VOID *)(UINTN)L.free_memory.base,
                        (VOID *)(UINTN)(L.free_memory.base + L.free_memory.size));
  if (Hob == NULL) {
    T->Status = PrePiGetErrorStatus ();
    return;
  }
  Status = PrePeiSetHobList (Hob);
  T->Status = Status;
  if (EFI_ERROR (Status)) return;

  Status = PrePiBuildResourceDescriptorHob (EFI_RESOURCE_SYSTEM_MEMORY,
    EFI_RESOURCE_ATTRIBUTE_PRESENT | EFI_RESOURCE_ATTRIBUTE_INITIALIZED |
    EFI_RESOURCE_ATTRIBUTE_TESTED | EFI_RESOURCE_ATTRIBUTE_WRITE_BACK_CACHEABLE,
    L.free_memory.base, L.free_memory.size);
  T->Status = Status;
  if (EFI_ERROR (Status)) return;

  Status = PrePiBuildResourceDescriptorHob (EFI_RESOURCE_MEMORY_RESERVED,
    EFI_RESOURCE_ATTRIBUTE_PRESENT,
    L.image.base, L.free_memory.base - L.image.base);
  T->Status = Status;
  if (EFI_ERROR (Status)) return;
  if (L.image.base + L.image.size > L.free_memory.base + L.free_memory.size) {
    Status = PrePiBuildResourceDescriptorHob (EFI_RESOURCE_MEMORY_RESERVED,
      EFI_RESOURCE_ATTRIBUTE_PRESENT,
      L.free_memory.base + L.free_memory.size,
      L.image.base + L.image.size - L.free_memory.base - L.free_memory.size);
    T->Status = Status;
    if (EFI_ERROR (Status)) return;
  }

  Status = PrePiBuildStackHob (C.StackBase, C.StackSize);
  T->Status = Status;
  if (EFI_ERROR (Status)) return;
  Status = PrePiBuildCpuHob (ArmGetPhysicalAddressBits (), 0);
  T->Status = Status;
  if (EFI_ERROR (Status)) return;
  Status = PrePiBuildFvHob (C.FvBase, C.FvSize);
  T->Status = Status;
  if (EFI_ERROR (Status)) return;
  if (BuildGuidDataHob (&mTraceGuid, &C.Trace, sizeof (C.Trace)) == NULL) {
    T->Status = PrePiGetErrorStatus ();
    return;
  }
  FdtBase = Extended.Fdt.base;
  if (BuildGuidDataHob (&mEntryArgHobGuid, &FdtBase, sizeof (FdtBase)) == NULL) {
    T->Status = PrePiGetErrorStatus ();
    return;
  }

  Status = SetBootMode (BOOT_WITH_FULL_CONFIGURATION);
  T->Status = Status;
  if (EFI_ERROR (Status)) return;
  Status = PrePiGetErrorStatus ();
  T->Status = Status;
  if (EFI_ERROR (Status)) return;
  ProcessLibraryConstructorList ();
  Status = PrePiGetErrorStatus ();
  T->Status = Status;
  if (EFI_ERROR (Status)) return;

  ZeroMem (Map, sizeof (Map));
  MapIdx = 0;
  Map[MapIdx].PhysicalBase = L.image.base;
  Map[MapIdx].VirtualBase  = L.image.base;
  Map[MapIdx].Length       = L.image.size;
  Map[MapIdx].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK;
  MapIdx++;

  Map[MapIdx].PhysicalBase = Extended.Fdt.base;
  Map[MapIdx].VirtualBase  = Extended.Fdt.base;
  Map[MapIdx].Length       = Extended.Fdt.size;
  Map[MapIdx].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK;
  MapIdx++;

  if (Extended.Initrd.size != 0) {
    Map[MapIdx].PhysicalBase = Extended.Initrd.base;
    Map[MapIdx].VirtualBase  = Extended.Initrd.base;
    Map[MapIdx].Length       = Extended.Initrd.size;
    Map[MapIdx].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK;
    MapIdx++;
  }

  for (Row = 32; Row < 48; ++Row) {
    UINT64 Page = (TB376FC_RAW_FB_BASE + Row * TB376FC_SAFE_FB_STRIDE + 128ULL) & ~4095ULL;
    Map[MapIdx].PhysicalBase = Page;
    Map[MapIdx].VirtualBase  = Page;
    Map[MapIdx].Length       = 4096;
    Map[MapIdx].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_UNCACHED_UNBUFFERED;
    MapIdx++;
  }

  Map[MapIdx].PhysicalBase = TB376FC_SAFE_FB_MAP_BASE;
  Map[MapIdx].VirtualBase  = TB376FC_SAFE_FB_MAP_BASE;
  Map[MapIdx].Length       = TB376FC_SAFE_FB_MAP_SIZE;
  Map[MapIdx].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_UNCACHED_UNBUFFERED;
  MapIdx++;

  T->Stage = 2;
  Status = ArmConfigureMmu (Map, &Table, &TableSize);
  T->Status = Status;
  if (EFI_ERROR (Status)) return;
  T->Stage = 3;

  Status = ArmSetMemoryAttributes (Extended.Fdt.base, Extended.Fdt.size, EFI_MEMORY_XP, EFI_MEMORY_XP);
  T->Status = Status;
  if (EFI_ERROR (Status)) return;
  if (Extended.Initrd.size != 0) {
    Status = ArmSetMemoryAttributes (Extended.Initrd.base, Extended.Initrd.size, EFI_MEMORY_XP, EFI_MEMORY_XP);
    T->Status = Status;
    if (EFI_ERROR (Status)) return;
  }
  for (Row = 32; Row < 48; ++Row) {
    UINT64 Page = (TB376FC_RAW_FB_BASE + Row * TB376FC_SAFE_FB_STRIDE + 128ULL) & ~4095ULL;
    Status = ArmSetMemoryAttributes (Page, 4096, EFI_MEMORY_XP, EFI_MEMORY_XP);
    T->Status = Status;
    if (EFI_ERROR (Status)) return;
  }
  Status = ArmSetMemoryAttributes (TB376FC_SAFE_FB_MAP_BASE, TB376FC_SAFE_FB_MAP_SIZE,
                                   EFI_MEMORY_XP, EFI_MEMORY_XP);
  T->Status = Status;
  if (EFI_ERROR (Status)) return;

  Tb376fcStageMarker ((volatile UINT8 *)(UINTN)TB376FC_RAW_FB_BASE, 0x0000FF);
  Status = LoadDxeCoreFromFv (NULL, 0);
  T->Status = Status;
  T->Stage = 4;
}
