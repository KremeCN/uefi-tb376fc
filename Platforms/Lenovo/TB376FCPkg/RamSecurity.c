/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Protocol/Security.h>
#include <Protocol/DevicePath.h>
#include <Library/UefiBootServicesTableLib.h>

/* Finite structural FV provenance filter, not cryptographic authentication.
   DXE supplies a valid device-path buffer; this API provides no buffer length. */
STATIC EFI_STATUS EFIAPI
Check (CONST EFI_SECURITY_ARCH_PROTOCOL *This, UINT32 AuthenticationStatus,
       CONST EFI_DEVICE_PATH_PROTOCOL *Path)
{
  UINTN Index;
  BOOLEAN Volume = FALSE, File = FALSE;
  (VOID)This;
  if ((Path == NULL) || ((AuthenticationStatus & ~0x03U) != 0)) {
    return EFI_SECURITY_VIOLATION;
  }
  for (Index = 0; Index < 4; Index++) {
    UINTN Length = ((UINTN)Path->Length[0] | ((UINTN)Path->Length[1] << 8));
    if (Path->Type == END_DEVICE_PATH_TYPE) {
      return (Path->SubType == END_ENTIRE_DEVICE_PATH_SUBTYPE &&
              Length == sizeof (*Path) && Volume && File) ?
             EFI_SUCCESS : EFI_SECURITY_VIOLATION;
    }
    if (!Volume && !File &&
        ((Path->Type == MEDIA_DEVICE_PATH &&
          Path->SubType == MEDIA_PIWG_FW_VOL_DP &&
          Length == sizeof (MEDIA_FW_VOL_DEVICE_PATH)) ||
         (Path->Type == HARDWARE_DEVICE_PATH &&
          Path->SubType == HW_MEMMAP_DP &&
          Length == sizeof (MEMMAP_DEVICE_PATH)))) {
      Volume = TRUE;
    } else if (Volume && !File && Path->Type == MEDIA_DEVICE_PATH &&
               Path->SubType == MEDIA_PIWG_FW_FILE_DP &&
               Length == sizeof (MEDIA_FW_VOL_FILEPATH_DEVICE_PATH)) {
      File = TRUE;
    } else {
      return EFI_SECURITY_VIOLATION;
    }
    Path = (CONST EFI_DEVICE_PATH_PROTOCOL *)((CONST UINT8 *)Path + Length);
  }
  return EFI_SECURITY_VIOLATION;
}
STATIC EFI_SECURITY_ARCH_PROTOCOL mSecurity = { Check };
EFI_STATUS EFIAPI RamSecurityEntry (EFI_HANDLE Image, EFI_SYSTEM_TABLE *Table)
{
  EFI_HANDLE Handle = NULL;
  (VOID)Image;
  (VOID)Table;
  return gBS->InstallProtocolInterface (&Handle, &gEfiSecurityArchProtocolGuid,
                                       EFI_NATIVE_INTERFACE, &mSecurity);
}
