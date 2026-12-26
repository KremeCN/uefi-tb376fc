/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiDxe.h>
#include <Protocol/Security.h>
#include <Protocol/Runtime.h>
#include <Protocol/Variable.h>
#include <Protocol/VariableWrite.h>
#include <Protocol/Cpu.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/BaseMemoryLib.h>
#include "RamServiceResult.h"

STATIC EFI_GUID mResultGuid = TB376FC_RAM_SERVICE_RESULT_GUID;
STATIC EFI_GUID mPrivate = { 0x924bf73f, 0x3e72, 0x4072, { 0x91, 0x71, 0xa8, 0x31, 0x56, 0x69, 0x6c, 0xef } };
STATIC TB376FC_RAM_SERVICE_RESULT mResult = {
  TB376FC_RAM_RESULT_VERSION, sizeof (TB376FC_RAM_SERVICE_RESULT),
  0, 0, EFI_NOT_READY, EFI_SUCCESS, 0, 0
};
STATIC EFI_GUID *mProviders[] = {
  &gEfiSecurityArchProtocolGuid, &gEfiRuntimeArchProtocolGuid,
  &gEfiVariableArchProtocolGuid, &gEfiVariableWriteArchProtocolGuid,
  &gEfiCpuArchProtocolGuid
};
STATIC EFI_EVENT mProviderEvents[4];
STATIC VOID *mRegistrations[4];
STATIC BOOLEAN mRunning;
STATIC BOOLEAN mAttempted;
STATIC UINTN mSignals;

STATIC VOID EFIAPI Notify (EFI_EVENT Event, VOID *Context)
{
  (VOID)Event;
  (VOID)Context;
  mSignals++;
}

STATIC VOID RunWitness (VOID)
{
  EFI_STATUS Status = EFI_SUCCESS;
  EFI_PHYSICAL_ADDRESS Page = 0;
  BOOLEAN PageAllocated = FALSE, Variable = FALSE, Installed = FALSE;
  VOID *Pool = NULL, *Found = NULL;
  EFI_MEMORY_DESCRIPTOR *Map = NULL;
  EFI_EVENT Event = NULL;
  EFI_HANDLE Handle = NULL;
  STATIC UINT32 Value = 0x376FC;
  UINT32 Crc, Read = 0, Attributes, DescriptorVersion;
  UINTN Size = 0, Capacity, MapKey, DescriptorSize = 0;

#define CHECK(Call) do { mResult.Step++; Status = (Call); if (EFI_ERROR (Status)) goto Done; } while (0)
#define VERIFY(Condition) do { mResult.Step++; if (!(Condition)) { Status = EFI_COMPROMISED_DATA; goto Done; } } while (0)
  CHECK (gBS->AllocatePages (AllocateAnyPages, EfiBootServicesData, 1, &Page));
  PageAllocated = TRUE;
  CHECK (gBS->AllocatePool (EfiBootServicesData, 64, &Pool));
  SetMem (Pool, 64, 0xA5);
  VERIFY (((UINT8 *)Pool)[63] == 0xA5);
  Status = gBS->GetMemoryMap (&Size, NULL, &MapKey, &DescriptorSize, &DescriptorVersion);
  VERIFY (Status == EFI_BUFFER_TOO_SMALL && DescriptorSize >= sizeof (*Map) &&
          Size > 0 && Size <= 1024 * 1024 && DescriptorSize <= 4096);
  Capacity = Size + 8 * DescriptorSize;
  CHECK (gBS->AllocatePool (EfiBootServicesData, Capacity, (VOID **)&Map));
  Size = Capacity;
  CHECK (gBS->GetMemoryMap (&Size, Map, &MapKey, &DescriptorSize, &DescriptorVersion));
  VERIFY (Size <= Capacity && DescriptorSize >= sizeof (*Map) &&
          Size != 0 && Size % DescriptorSize == 0 &&
          DescriptorVersion == EFI_MEMORY_DESCRIPTOR_VERSION);
  CHECK (gBS->FreePool (Map));
  Map = NULL;
  mResult.Services |= RAM_SERVICE_MEMORY_MAP;
  mSignals = 0;
  CHECK (gBS->CreateEvent (EVT_NOTIFY_SIGNAL, TPL_NOTIFY, Notify, NULL, &Event));
  CHECK (gBS->SignalEvent (Event));
  VERIFY (mSignals == 1);
  CHECK (gBS->CloseEvent (Event));
  Event = NULL;
  mResult.Services |= RAM_SERVICE_EVENT;
  CHECK (gBS->InstallProtocolInterface (&Handle, &mPrivate, EFI_NATIVE_INTERFACE, &Value));
  Installed = TRUE;
  CHECK (gBS->LocateProtocol (&mPrivate, NULL, &Found));
  VERIFY (Found == &Value);
  CHECK (gBS->UninstallProtocolInterface (Handle, &mPrivate, &Value));
  Installed = FALSE;
  mResult.Services |= RAM_SERVICE_PROTOCOL;
  CHECK (gBS->CalculateCrc32 ("123456789", 9, &Crc));
  VERIFY (Crc == 0xCBF43926);
  mResult.Services |= RAM_SERVICE_CRC32;
  Attributes = EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS;
  CHECK (gRT->SetVariable (L"RamWitness", &mPrivate, Attributes, sizeof (Value), &Value));
  Variable = TRUE;
  Size = sizeof (Read);
  CHECK (gRT->GetVariable (L"RamWitness", &mPrivate, &Attributes, &Size, &Read));
  VERIFY (Size == sizeof (Read) && Read == Value && Attributes ==
          (EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS));
  Value++;
  CHECK (gRT->SetVariable (L"RamWitness", &mPrivate, Attributes, sizeof (Value), &Value));
  Size = sizeof (Read);
  CHECK (gRT->GetVariable (L"RamWitness", &mPrivate, NULL, &Size, &Read));
  VERIFY (Size == sizeof (Read) && Read == Value);
  CHECK (gRT->SetVariable (L"RamWitness", &mPrivate, 0, 0, NULL));
  Variable = FALSE;
  Size = sizeof (Read);
  VERIFY (gRT->GetVariable (L"RamWitness", &mPrivate, NULL, &Size, &Read) == EFI_NOT_FOUND);
  mResult.Services |= RAM_SERVICE_VARIABLE;
  CHECK (gBS->FreePool (Pool));
  Pool = NULL;
  mResult.Services |= RAM_SERVICE_POOL;
  CHECK (gBS->FreePages (Page, 1));
  PageAllocated = FALSE;
  mResult.Services |= RAM_SERVICE_PAGES;
Done:
#define CLEAN(Call) do { EFI_STATUS Cleanup = (Call); if (EFI_ERROR (Cleanup)) { if (!EFI_ERROR (mResult.CleanupStatus)) mResult.CleanupStatus = Cleanup; if (!EFI_ERROR (Status)) Status = Cleanup; } } while (0)
  if (Variable) CLEAN (gRT->SetVariable (L"RamWitness", &mPrivate, 0, 0, NULL));
  if (Installed) CLEAN (gBS->UninstallProtocolInterface (Handle, &mPrivate, &Value));
  if (Event != NULL) CLEAN (gBS->CloseEvent (Event));
  if (Map != NULL) CLEAN (gBS->FreePool (Map));
  if (Pool != NULL) CLEAN (gBS->FreePool (Pool));
  if (PageAllocated) CLEAN (gBS->FreePages (Page, 1));
  mResult.Status = Status;
#undef CHECK
#undef VERIFY
#undef CLEAN
}

STATIC VOID EFIAPI ProvidersChanged (EFI_EVENT Event, VOID *Context)
{
  UINTN Index;
  VOID *Protocol;
  (VOID)Event;
  (VOID)Context;
  if (mRunning || mAttempted) return;
  mRunning = TRUE;
  mResult.Completed = 0;
  mResult.Providers = 0;
  for (Index = 0; Index < ARRAY_SIZE (mProviders); Index++) {
    if (!EFI_ERROR (gBS->LocateProtocol (mProviders[Index], NULL, &Protocol))) {
      mResult.Providers |= ((UINT64)1 << Index);
    }
  }
  if ((mResult.Providers & RAM_PROVIDER_REQUIRED) == RAM_PROVIDER_REQUIRED) {
    mAttempted = TRUE;
    RunWitness ();
    for (Index = 0; Index < ARRAY_SIZE (mProviderEvents); Index++) {
      if (mProviderEvents[Index] != NULL) {
        EFI_STATUS Status = gBS->CloseEvent (mProviderEvents[Index]);
        if (EFI_ERROR (Status)) {
          if (!EFI_ERROR (mResult.CleanupStatus)) mResult.CleanupStatus = Status;
          if (!EFI_ERROR (mResult.Status)) mResult.Status = Status;
        } else {
          mProviderEvents[Index] = NULL;
        }
      }
    }
  }
  mResult.Completed = 1;
  mRunning = FALSE;
}

EFI_STATUS EFIAPI RamWitnessEntry (EFI_HANDLE Image, EFI_SYSTEM_TABLE *Table)
{
  EFI_STATUS Status;
  EFI_HANDLE Handle = NULL;
  UINTN Index;
  (VOID)Image;
  (VOID)Table;
  Status = gBS->InstallProtocolInterface (&Handle, &mResultGuid, EFI_NATIVE_INTERFACE, &mResult);
  if (EFI_ERROR (Status)) return Status;
  for (Index = 0; Index < ARRAY_SIZE (mProviderEvents); Index++) {
    Status = gBS->CreateEvent (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, ProvidersChanged, NULL, &mProviderEvents[Index]);
    if (EFI_ERROR (Status)) break;
    Status = gBS->RegisterProtocolNotify (mProviders[Index], mProviderEvents[Index], &mRegistrations[Index]);
    if (EFI_ERROR (Status)) break;
  }
  if (EFI_ERROR (Status)) {
    mAttempted = TRUE;
    mResult.Status = Status;
    for (Index = 0; Index < ARRAY_SIZE (mProviderEvents); Index++) {
      if (mProviderEvents[Index] != NULL) {
        EFI_STATUS Cleanup = gBS->CloseEvent (mProviderEvents[Index]);
        if (EFI_ERROR (Cleanup) && !EFI_ERROR (mResult.CleanupStatus)) mResult.CleanupStatus = Cleanup;
      }
    }
    mResult.Completed = 1;
    /* Keep the installed diagnostic interface alive even on setup failure. */
    return EFI_SUCCESS;
  }
  ProvidersChanged (NULL, NULL);
  return EFI_SUCCESS;
}
