/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef TB376FC_SPMI_KEYPAD_DXE_H_
#define TB376FC_SPMI_KEYPAD_DXE_H_

#include <Uefi.h>

#define TB376FC_SPMI_KEYPAD_DIAG_GUID \
  { 0x067f391a, 0x82e5, 0x4cb6, { 0xa9, 0x72, 0x37, 0x6f, 0xc0, 0x01, 0x00, 0x30 } }

#define TB376FC_SPMI_KEYPAD_DP_GUID \
  { 0x067f391a, 0x82e5, 0x4cb6, { 0xa9, 0x72, 0x37, 0x6f, 0xc0, 0x01, 0x00, 0x31 } }

#define TB376FC_SPMI_KEYPAD_DIAG_VERSION  1U

#define TB376FC_SPMI_CORE_PHYS_BASE    0x0c400000ULL
#define TB376FC_SPMI_CORE_SIZE         0x00003000ULL
#define TB376FC_SPMI_OBSRVR_PHYS_BASE  0x0c440000ULL
#define TB376FC_SPMI_OBSRVR_SIZE       0x00080000ULL

#define TB376FC_SPMI_PPID_PON     0x0013U
#define TB376FC_SPMI_PPID_VOL_UP  0x018DU
#define TB376FC_SPMI_REG_RT_STS   0x10U

#define TB376FC_PON_RT_STS_KPDPWR_N  0x80U
#define TB376FC_PON_RT_STS_RESIN_N   0x40U
#define TB376FC_GPIO_RT_STS_PIN_LVL  0x01U

#define TB376FC_KEYPAD_MASK_VOL_UP    0x01U
#define TB376FC_KEYPAD_MASK_VOL_DOWN  0x02U
#define TB376FC_KEYPAD_MASK_POWER     0x04U

typedef
EFI_STATUS
(EFIAPI *TB376FC_SPMI_KEYPAD_SAMPLE_RAW)(
  UINT8  *PonSts,
  UINT8  *VolUpSts,
  UINT8  *PressedMask
  );

typedef struct {
  UINT32                          Version;
  UINT32                          HwVersion;
  INT32                           PonApid;
  INT32                           VolUpApid;
  UINT8                           LastPonRtSts;
  UINT8                           LastVolUpRtSts;
  UINT8                           InputInstalled;
  UINT8                           Reserved;
  UINT32                          PollCount;
  UINT32                          KeyEvents;
  TB376FC_SPMI_KEYPAD_SAMPLE_RAW  SampleRaw;
} TB376FC_SPMI_KEYPAD_DIAG;

EFI_STATUS
EFIAPI
SpmiKeypadDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  );

#endif
