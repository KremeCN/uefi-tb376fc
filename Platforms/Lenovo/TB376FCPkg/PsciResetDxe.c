/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiDxe.h>
#include <Protocol/Reset.h>
#include <Library/BaseLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

#define PSCI_SYSTEM_OFF    0x84000008ULL
#define PSCI_SYSTEM_RESET  0x84000009ULL

#ifdef TB376FC_PSCI_HOST_TEST
typedef UINT64 (EFIAPI *TB376FC_PSCI_SMC_HOOK)(
  IN UINT64  FunctionId,
  IN UINT64  Arg1,
  IN UINT64  Arg2,
  IN UINT64  Arg3
  );

extern TB376FC_PSCI_SMC_HOOK  gTb376fcPsciSmcHook;

STATIC
UINT64
EFIAPI
Tb376fcPsciSmc (
  IN UINT64  FunctionId,
  IN UINT64  Arg1,
  IN UINT64  Arg2,
  IN UINT64  Arg3
  )
{
  if (gTb376fcPsciSmcHook != NULL) {
    return gTb376fcPsciSmcHook (FunctionId, Arg1, Arg2, Arg3);
  }

  return 0ULL;
}
#else
UINT64
EFIAPI
Tb376fcPsciSmc (
  IN UINT64  FunctionId,
  IN UINT64  Arg1,
  IN UINT64  Arg2,
  IN UINT64  Arg3
  );
#endif

VOID
EFIAPI
Tb376fcResetSystem (
  IN EFI_RESET_TYPE  ResetType,
  IN EFI_STATUS      ResetStatus,
  IN UINTN           DataSize,
  IN VOID            *ResetData OPTIONAL
  );

EFI_STATUS
EFIAPI
PsciResetDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  );

VOID
EFIAPI
Tb376fcResetSystem (
  IN EFI_RESET_TYPE  ResetType,
  IN EFI_STATUS      ResetStatus,
  IN UINTN           DataSize,
  IN VOID            *ResetData OPTIONAL
  )
{
  UINT64  FnId;

  (VOID)ResetStatus;
  (VOID)DataSize;
  (VOID)ResetData;

  switch (ResetType) {
    case EfiResetShutdown:
      FnId = PSCI_SYSTEM_OFF;
      break;

    case EfiResetCold:
    case EfiResetWarm:
    case EfiResetPlatformSpecific:
    default:
      FnId = PSCI_SYSTEM_RESET;
      break;
  }

  (VOID)Tb376fcPsciSmc (FnId, 0ULL, 0ULL, 0ULL);

  CpuDeadLoop ();
}

EFI_STATUS
EFIAPI
PsciResetDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_HANDLE  ResetHandle;
  UINT32      Crc;

  (VOID)ImageHandle;
  (VOID)SystemTable;

  if ((gBS == NULL) || (gRT == NULL) || (gBS->InstallMultipleProtocolInterfaces == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  gRT->ResetSystem = Tb376fcResetSystem;

  if ((gBS->CalculateCrc32 != NULL) && (gRT->Hdr.HeaderSize >= sizeof (EFI_TABLE_HEADER))) {
    Crc            = 0U;
    gRT->Hdr.CRC32 = 0U;
    if (!EFI_ERROR (gBS->CalculateCrc32 (gRT, gRT->Hdr.HeaderSize, &Crc))) {
      gRT->Hdr.CRC32 = Crc;
    }
  }

  ResetHandle = NULL;
  Status      = gBS->InstallMultipleProtocolInterfaces (
                       &ResetHandle,
                       &gEfiResetArchProtocolGuid,
                       NULL,
                       NULL
                       );
  return Status;
}
