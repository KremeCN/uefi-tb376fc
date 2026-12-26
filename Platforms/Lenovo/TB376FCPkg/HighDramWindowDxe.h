/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef TB376FC_STAGE6_MEMORY_WINDOW_DXE_H_
#define TB376FC_STAGE6_MEMORY_WINDOW_DXE_H_

#include <PiDxe.h>

/*
 * /memory@8c0000000 in tb376fc.dts spans [0x8c0000000, 0xa00000000) (5 GiB, unreserved through
 * 0x9f4110000). DarwinBoot's 1 GiB (0x40000000) owned window aligns to [0x8c0004000, 0x900004000)
 * while DxeCore allocates BootServicesData top-down from the highest free address (UniXNU GOP UI +
 * DarwinBoot ReadFile buffers for the ~91 MiB ipados-27.0.1 MH_FILESET kernel.macho + payload).
 * Exposing 1.5 GiB [0x8c0000000, 0x920000000) provides the full 1 GiB XNU window at 0x8c0004000
 * plus 512 MiB top-down UEFI BootServices headroom without encroachment.
 */
#define TB376FC_STAGE6_WINDOW_BASE       0x8c0000000ULL
#define TB376FC_STAGE6_XNU_OWNED_LENGTH  0x40000000ULL
#define TB376FC_STAGE6_WINDOW_LENGTH     0x60000000ULL

#define TB376FC_STAGE6_WINDOW_CAPS \
  (EFI_MEMORY_UC | EFI_MEMORY_WC | EFI_MEMORY_WT | EFI_MEMORY_WB | \
   EFI_MEMORY_UCE | EFI_MEMORY_WP | EFI_MEMORY_RP | EFI_MEMORY_XP)

#define TB376FC_STAGE6_WINDOW_DIAG_GUID \
  { 0x067f391a, 0x82e5, 0x4cb6, { 0xa9, 0x72, 0x37, 0x6f, 0xc0, 0x01, 0x00, 0x61 } }

typedef struct {
  UINT64        Base;
  UINT64        Length;
  EFI_STATUS    MapStatus;
  EFI_STATUS    AddStatus;
  BOOLEAN       ProbeOk;
} TB376FC_STAGE6_WINDOW_DIAG;

EFI_STATUS
EFIAPI
Stage6MemoryWindowDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  );

#endif
