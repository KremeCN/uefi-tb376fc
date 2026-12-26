/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#undef NULL
#include <PiDxe.h>
#include <Protocol/HardwareInterrupt.h>
#include "Exception.c"
#include "CpuDxe.c"

static EFI_STATUS InjectedStatus;
static unsigned ExceptionCalls, DisableCalls, AbortCalls, InstallCalls;
static unsigned DmaCalls, SyncCalls, EventCalls, NotifyCalls;
EFI_MEMORY_ATTRIBUTE_PROTOCOL mMemoryAttribute;
DXE_MEMORY_PROTECTION_SETTINGS gDxeMps;
EFI_GUID gEfiCpuArchProtocolGuid, gEfiMemoryAttributeProtocolGuid;
EFI_GUID gHardwareInterruptProtocolGuid, gIdleLoopEventGuid;

EFI_STATUS EFIAPI InitializeCpuExceptionHandlers (EFI_VECTOR_HANDOFF_INFO *Info) {
  assert (Info == NULL);
  ExceptionCalls++;
  return InjectedStatus;
}
EFI_STATUS EFIAPI RegisterCpuInterruptHandler (EFI_EXCEPTION_TYPE Type, EFI_CPU_INTERRUPT_HANDLER Handler) {
  (void)Type; (void)Handler; return EFI_SUCCESS;
}
UINTN EFIAPI ArmDisableInterrupts (VOID) { DisableCalls++; return 0; }
VOID EFIAPI ArmEnableInterrupts (VOID) { }
BOOLEAN EFIAPI ArmGetInterruptState (VOID) { return FALSE; }
VOID EFIAPI ArmEnableAsynchronousAbort (VOID) { AbortCalls++; }
UINT32 EFIAPI ArmCacheWritebackGranule (VOID) { DmaCalls++; return 64; }
VOID EFIAPI CpuSleep (VOID) { }
VOID *EFIAPI WriteBackDataCacheRange (VOID *Address, UINTN Length) { (void)Length; return Address; }
VOID *EFIAPI InvalidateDataCacheRange (VOID *Address, UINTN Length) { (void)Length; return Address; }
VOID *EFIAPI WriteBackInvalidateDataCacheRange (VOID *Address, UINTN Length) { (void)Length; return Address; }
EFI_STATUS EFIAPI CpuSetMemoryAttributes (EFI_CPU_ARCH_PROTOCOL *This, EFI_PHYSICAL_ADDRESS Base, UINT64 Length, UINT64 Attributes) {
  (void)This; (void)Base; (void)Length; (void)Attributes; return EFI_SUCCESS;
}
EFI_STATUS SyncCacheConfig (EFI_CPU_ARCH_PROTOCOL *Cpu) { assert (Cpu != NULL); SyncCalls++; return EFI_SUCCESS; }
RETURN_STATUS ArmSetMemoryAttributes (EFI_PHYSICAL_ADDRESS Base, UINT64 Length, UINT64 Attributes, UINT64 Mask) {
  (void)Base; (void)Length; (void)Attributes; (void)Mask; abort ();
}
VOID *EFIAPI AllocatePool (UINTN Size) { (void)Size; abort (); }
VOID EFIAPI FreePool (VOID *Buffer) { (void)Buffer; abort (); }
BOOLEAN EFIAPI DebugAssertEnabled (VOID) { return TRUE; }
BOOLEAN EFIAPI DebugPrintEnabled (VOID) { return FALSE; }
BOOLEAN EFIAPI DebugCodeEnabled (VOID) {
#ifdef MDEPKG_NDEBUG
  return FALSE;
#else
  return TRUE;
#endif
}
BOOLEAN EFIAPI DebugPrintLevelEnabled (CONST UINTN Level) { (void)Level; return FALSE; }
VOID EFIAPI DebugAssert (CONST CHAR8 *File, UINTN Line, CONST CHAR8 *Description) {
  fprintf (stderr, "%s:%lu: %s\n", File, (unsigned long)Line, Description); abort ();
}
VOID EFIAPI DebugPrint (UINTN Level, CONST CHAR8 *Format, ...) { (void)Level; (void)Format; }
static EFI_STATUS EFIAPI Install (EFI_HANDLE *Handle, ...) {
  assert (Handle != NULL); assert (ExceptionCalls == 1); InstallCalls++; return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI CreateEvent (UINT32 Type, EFI_TPL Tpl, EFI_EVENT_NOTIFY Notify, CONST VOID *Context, CONST EFI_GUID *Guid, EFI_EVENT *Event) {
  (void)Type; (void)Tpl; (void)Notify; (void)Context; (void)Guid;
  EventCalls++; *Event = (EFI_EVENT)(UINTN)1; return EFI_SUCCESS;
}
EFI_EVENT EFIAPI EfiCreateProtocolNotifyEvent (EFI_GUID *Guid, EFI_TPL Tpl, EFI_EVENT_NOTIFY Notify, VOID *Context, VOID **Registration) {
  (void)Guid; (void)Tpl; (void)Notify; (void)Context; (void)Registration;
  NotifyCalls++; return (EFI_EVENT)(UINTN)1;
}
static EFI_BOOT_SERVICES BootServices = {
  .InstallMultipleProtocolInterfaces = Install,
  .CreateEventEx = CreateEvent
};
EFI_BOOT_SERVICES *gBS = &BootServices;

static void Reset (EFI_STATUS Status) {
  InjectedStatus = Status;
  ExceptionCalls = DisableCalls = AbortCalls = InstallCalls = 0;
  DmaCalls = SyncCalls = EventCalls = NotifyCalls = 0;
}
int main (void) {
  const EFI_STATUS Errors[] = { EFI_DEVICE_ERROR, EFI_UNSUPPORTED, EFI_INVALID_PARAMETER, EFI_OUT_OF_RESOURCES };
  for (unsigned i = 0; i < sizeof Errors / sizeof Errors[0]; i++) {
    Reset (Errors[i]);
    assert (InitializeExceptions () == Errors[i]);
    assert (ExceptionCalls == 1 && AbortCalls == 0);
    Reset (Errors[i]);
    assert (CpuDxeInitialize (NULL, NULL) == Errors[i]);
    assert (ExceptionCalls == 1 && DisableCalls == 1 && AbortCalls == 0);
    assert (InstallCalls == 0 && DmaCalls == 0 && SyncCalls == 0);
    assert (EventCalls == 0 && NotifyCalls == 0);
  }
  Reset (EFI_SUCCESS);
  assert (CpuDxeInitialize (NULL, NULL) == EFI_SUCCESS);
  assert (ExceptionCalls == 1 && DisableCalls == 1 && InstallCalls == 1);
  assert (DmaCalls == 1 && SyncCalls == 1 && EventCalls == 1 && NotifyCalls == 1);
#ifdef MDEPKG_NDEBUG
  assert (AbortCalls == 0);
#else
  assert (AbortCalls == 1);
#endif
  puts ("production CpuDxe exception failure/success host tests passed");
  return 0;
}
