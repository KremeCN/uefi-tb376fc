/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/Cpu.h>
#include "HighDramWindowDxe.h"

#ifndef TB376FC_STAGE6_WINDOW_DEFAULT_BASE
#define TB376FC_STAGE6_WINDOW_DEFAULT_BASE  TB376FC_STAGE6_WINDOW_BASE
#endif

#ifndef TB376FC_STAGE6_WINDOW_DEFAULT_LENGTH
#define TB376FC_STAGE6_WINDOW_DEFAULT_LENGTH  TB376FC_STAGE6_WINDOW_LENGTH
#endif

#define TB376FC_STAGE6_PROBE_PATTERN_0  0x5AA5F00D376FC060ULL
#define TB376FC_STAGE6_PROBE_PATTERN_1  0xA55A0FF2C8903F9FULL
#define TB376FC_STAGE6_PROBE_PATTERN_2  0x3C6EF372FE94F82BULL

UINT64  mStage6WindowBase   = TB376FC_STAGE6_WINDOW_DEFAULT_BASE;
UINT64  mStage6WindowLength = TB376FC_STAGE6_WINDOW_DEFAULT_LENGTH;

STATIC EFI_GUID                    mStage6WindowDiagGuid = TB376FC_STAGE6_WINDOW_DIAG_GUID;
STATIC TB376FC_STAGE6_WINDOW_DIAG  mStage6WindowDiag     = {
  TB376FC_STAGE6_WINDOW_BASE,
  TB376FC_STAGE6_WINDOW_LENGTH,
  EFI_NOT_READY,
  EFI_NOT_READY,
  FALSE
};

STATIC
BOOLEAN
Stage6ProbeWord64 (
  IN volatile UINT64  *WordPtr,
  IN UINT64           Mask
  )
{
  UINT64  Orig;
  UINT64  Pat1;
  UINT64  Pat2;

  if ((WordPtr == NULL) || (((UINTN)WordPtr & 0x7U) != 0U)) {
    return FALSE;
  }

  Orig = *WordPtr;
  Pat1 = Orig ^ Mask;
  *WordPtr = Pat1;
  MemoryFence ();
  if (*WordPtr != Pat1) {
    *WordPtr = Orig;
    MemoryFence ();
    return FALSE;
  }

  Pat2 = ~Pat1;
  *WordPtr = Pat2;
  MemoryFence ();
  if (*WordPtr != Pat2) {
    *WordPtr = Orig;
    MemoryFence ();
    return FALSE;
  }

  *WordPtr = Orig;
  MemoryFence ();
  return (*WordPtr == Orig);
}

STATIC
BOOLEAN
Stage6SanityProbeWindow (
  IN UINT64  Base,
  IN UINT64  Length
  )
{
  volatile UINT64  *FirstWord;
  volatile UINT64  *OneGibWord;
  volatile UINT64  *LastWord;

  if ((Base == 0ULL) || (Length < 16ULL) || ((Base & 0x7ULL) != 0ULL) || ((Length & 0x7ULL) != 0ULL)) {
    return FALSE;
  }

  FirstWord = (volatile UINT64 *)(UINTN)Base;
  LastWord  = (volatile UINT64 *)(UINTN)(Base + Length - sizeof (UINT64));

  if (!Stage6ProbeWord64 (FirstWord, TB376FC_STAGE6_PROBE_PATTERN_0)) {
    return FALSE;
  }

  if (Length > TB376FC_STAGE6_XNU_OWNED_LENGTH) {
    OneGibWord = (volatile UINT64 *)(UINTN)(Base + TB376FC_STAGE6_XNU_OWNED_LENGTH - sizeof (UINT64));
    if (!Stage6ProbeWord64 (OneGibWord, TB376FC_STAGE6_PROBE_PATTERN_2)) {
      return FALSE;
    }
  }

  if (!Stage6ProbeWord64 (LastWord, TB376FC_STAGE6_PROBE_PATTERN_1)) {
    return FALSE;
  }

  return TRUE;
}

EFI_STATUS
EFIAPI
Stage6MemoryWindowDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS             Status;
  EFI_CPU_ARCH_PROTOCOL  *Cpu = NULL;
  EFI_HANDLE             DiagHandle = NULL;
  UINT64                 Base;
  UINT64                 Length;

  (VOID)ImageHandle;
  (VOID)SystemTable;

  if (gBS == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Base   = mStage6WindowBase;
  Length = mStage6WindowLength;

  mStage6WindowDiag.Base      = Base;
  mStage6WindowDiag.Length    = Length;
  mStage6WindowDiag.MapStatus = EFI_NOT_READY;
  mStage6WindowDiag.AddStatus = EFI_NOT_READY;
  mStage6WindowDiag.ProbeOk   = FALSE;

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &DiagHandle,
                  &mStage6WindowDiagGuid,
                  &mStage6WindowDiag,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gBS->LocateProtocol (&gEfiCpuArchProtocolGuid, NULL, (VOID **)&Cpu);
  if (EFI_ERROR (Status) || (Cpu == NULL) || (Cpu->SetMemoryAttributes == NULL)) {
    mStage6WindowDiag.MapStatus = EFI_ERROR (Status) ? Status : EFI_NOT_FOUND;
    return EFI_SUCCESS;
  }

  Status = Cpu->SetMemoryAttributes (Cpu, Base, Length, EFI_MEMORY_WB);
  mStage6WindowDiag.MapStatus = Status;
  if (EFI_ERROR (Status)) {
    return EFI_SUCCESS;
  }

  mStage6WindowDiag.ProbeOk = Stage6SanityProbeWindow (Base, Length);
  if (!mStage6WindowDiag.ProbeOk) {
    mStage6WindowDiag.AddStatus = EFI_DEVICE_ERROR;
    return EFI_SUCCESS;
  }

  if ((gDS == NULL) || (gDS->AddMemorySpace == NULL) || (gDS->SetMemorySpaceAttributes == NULL)) {
    mStage6WindowDiag.AddStatus = EFI_NOT_AVAILABLE_YET;
    return EFI_SUCCESS;
  }

  Status = gDS->AddMemorySpace (
                  EfiGcdMemoryTypeSystemMemory,
                  Base,
                  Length,
                  TB376FC_STAGE6_WINDOW_CAPS
                  );
  if (!EFI_ERROR (Status)) {
    Status = gDS->SetMemorySpaceAttributes (
                    Base,
                    Length,
                    EFI_MEMORY_WB
                    );
  }

  mStage6WindowDiag.AddStatus = Status;
  return EFI_SUCCESS;
}
