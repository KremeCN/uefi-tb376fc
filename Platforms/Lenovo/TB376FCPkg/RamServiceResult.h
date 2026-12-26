/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef TB376FC_RAM_SERVICE_RESULT_H
#define TB376FC_RAM_SERVICE_RESULT_H

#include <Uefi.h>

#define TB376FC_RAM_SERVICE_RESULT_GUID \
  { 0x513a49f2, 0x6d81, 0x4b3c, { 0x9a, 0x74, 0xd2, 0x38, 0x67, 0xc1, 0x05, 0xbe } }
#define TB376FC_RAM_RESULT_VERSION 1
#define RAM_PROVIDER_SECURITY BIT0
#define RAM_PROVIDER_RUNTIME BIT1
#define RAM_PROVIDER_VARIABLE BIT2
#define RAM_PROVIDER_VARIABLE_WRITE BIT3
#define RAM_PROVIDER_CPU BIT4
#define RAM_PROVIDER_REQUIRED (BIT0 | BIT1 | BIT2 | BIT3)
#define RAM_SERVICE_PAGES BIT0
#define RAM_SERVICE_POOL BIT1
#define RAM_SERVICE_MEMORY_MAP BIT2
#define RAM_SERVICE_EVENT BIT3
#define RAM_SERVICE_PROTOCOL BIT4
#define RAM_SERVICE_CRC32 BIT5
#define RAM_SERVICE_VARIABLE BIT6
#define RAM_SERVICE_REQUIRED (BIT0 | BIT1 | BIT2 | BIT3 | BIT4 | BIT5 | BIT6)

/* Boot-services lifetime only. No shared trace writes; no full-UEFI readiness claim.
   Status is the first service/cleanup failure, or EFI_NOT_READY for missing
   providers. Completed is committed last after all bounded cleanup attempts. */
typedef struct {
  UINT32      Version;
  UINT32      Length;
  UINT64      Providers;
  UINT64      Services;
  EFI_STATUS  Status;
  EFI_STATUS  CleanupStatus;
  UINT32      Step;
  UINT32      Completed;
} TB376FC_RAM_SERVICE_RESULT;

#endif
