/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiDxe.h>
#include <Protocol/Cpu.h>
#include <Protocol/DevicePath.h>
#include <Protocol/SimpleTextIn.h>
#include <Library/BaseLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include "SpmiKeypadDxe.h"

#ifndef TB376FC_SPMI_CORE_DEFAULT_BASE
#define TB376FC_SPMI_CORE_DEFAULT_BASE  TB376FC_SPMI_CORE_PHYS_BASE
#endif

#ifndef TB376FC_SPMI_OBSRVR_DEFAULT_BASE
#define TB376FC_SPMI_OBSRVR_DEFAULT_BASE  TB376FC_SPMI_OBSRVR_PHYS_BASE
#endif

#ifndef TB376FC_SPMI_MMIO_READ32
#define TB376FC_SPMI_MMIO_READ32(Addr)  (*(volatile CONST UINT32 *)(UINTN)(Addr))
#endif

#ifndef TB376FC_SPMI_MMIO_WRITE32
#define TB376FC_SPMI_MMIO_WRITE32(Addr, Val)  (*(volatile UINT32 *)(UINTN)(Addr) = (Val))
#endif

#define TB376FC_SPMI_EE                  0U
#define TB376FC_PMIC_ARB_VERSION_OFF     0x0000U
#define TB376FC_PMIC_ARB_V5_MIN          0x20010000U
#define TB376FC_PMIC_ARB_V7_MIN          0x70000000U
#define TB376FC_PMIC_ARB_V7_MAX_EXCL     0x80000000U
#define TB376FC_PMIC_ARB_V5_APID_MAP     0x0900U
#define TB376FC_PMIC_ARB_V5_MAX_APIDS    512U
#define TB376FC_PMIC_ARB_V5_OBS_EE       0x10000U
#define TB376FC_PMIC_ARB_V5_OBS_STRIDE   0x80U
#define TB376FC_PMIC_ARB_V7_APID_MAP     0x2000U
#define TB376FC_PMIC_ARB_V7_MAX_APIDS    1024U
#define TB376FC_PMIC_ARB_V7_OBS_EE       0x8000U
#define TB376FC_PMIC_ARB_V7_OBS_STRIDE   0x20U

#define TB376FC_PMIC_ARB_CMD             0x00U
#define TB376FC_PMIC_ARB_STATUS          0x08U
#define TB376FC_PMIC_ARB_RDATA0          0x18U
#define TB376FC_PMIC_ARB_OP_EXT_READL    1U
#define TB376FC_PMIC_ARB_STATUS_DONE     0x01U
#define TB376FC_PMIC_ARB_STATUS_ERR_MASK 0x0EU
#define TB376FC_SPMI_POLL_MAX_ITER       2000U

#define TB376FC_KEYPAD_POLL_PERIOD_100NS     200000ULL /* 20 ms */
#define TB376FC_KEYPAD_REPEAT_INITIAL_TICKS  20U       /* 400 ms */
#define TB376FC_KEYPAD_REPEAT_PERIOD_TICKS   6U        /* 120 ms */
#define TB376FC_KEYPAD_RING_CAPACITY         16U

typedef VOID (*TB376FC_SPMI_OBSRVR_CMD_HOOK)(
  UINTN   ChBase,
  UINT32  Apid,
  UINT32  Cmd
  );

#pragma pack(1)
typedef struct {
  VENDOR_DEVICE_PATH          Vendor;
  EFI_DEVICE_PATH_PROTOCOL    End;
} TB376FC_KEYPAD_DEVICE_PATH;
#pragma pack()

STATIC_ASSERT (sizeof (TB376FC_KEYPAD_DEVICE_PATH) == 24U, "Unexpected keypad device path size");

UINTN                         mSpmiCoreBase      = (UINTN)TB376FC_SPMI_CORE_DEFAULT_BASE;
UINTN                         mSpmiObsrvrBase    = (UINTN)TB376FC_SPMI_OBSRVR_DEFAULT_BASE;
TB376FC_SPMI_OBSRVR_CMD_HOOK  mSpmiObsrvrCmdHook = NULL;

STATIC EFI_GUID  mSpmiKeypadDiagGuid = TB376FC_SPMI_KEYPAD_DIAG_GUID;

STATIC TB376FC_KEYPAD_DEVICE_PATH  mKeypadDevicePath = {
  {
    {
      HARDWARE_DEVICE_PATH,
      HW_VENDOR_DP,
      {
        (UINT8)(sizeof (VENDOR_DEVICE_PATH)),
        (UINT8)(sizeof (VENDOR_DEVICE_PATH) >> 8)
      }
    },
    TB376FC_SPMI_KEYPAD_DP_GUID
  },
  {
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    {
      (UINT8)(sizeof (EFI_DEVICE_PATH_PROTOCOL)),
      (UINT8)(sizeof (EFI_DEVICE_PATH_PROTOCOL) >> 8)
    }
  }
};

STATIC BOOLEAN        mSpmiMapped      = FALSE;
STATIC BOOLEAN        mArbValid        = FALSE;
STATIC BOOLEAN        mVolUpReadable   = FALSE;
STATIC UINT32         mArbApidMapOff   = 0U;
STATIC UINT32         mArbMaxApids     = 0U;
STATIC UINT32         mArbObsEeStride  = 0U;
STATIC UINT32         mArbObsStride    = 0U;

STATIC EFI_EVENT      mWaitForKeyEvent = NULL;
STATIC EFI_EVENT      mPollTimerEvent  = NULL;

STATIC EFI_INPUT_KEY  mKeyRing[TB376FC_KEYPAD_RING_CAPACITY];
STATIC UINT32         mKeyHead         = 0U;
STATIC UINT32         mKeyTail         = 0U;
STATIC UINT32         mKeyCount        = 0U;

STATIC UINT8          mPrevPressedMask = 0U;
STATIC UINT8          mRepeatBit       = 0U;
STATIC UINT32         mRepeatTicks     = 0U;

STATIC
EFI_STATUS
EFIAPI
SpmiKeypadSampleRaw (
  OUT UINT8  *PonSts OPTIONAL,
  OUT UINT8  *VolUpSts OPTIONAL,
  OUT UINT8  *PressedMask OPTIONAL
  );

STATIC TB376FC_SPMI_KEYPAD_DIAG  mDiag = {
  TB376FC_SPMI_KEYPAD_DIAG_VERSION,
  0U,
  -1,
  -1,
  0U,
  0U,
  0U,
  0U,
  0U,
  0U,
  SpmiKeypadSampleRaw
};

STATIC inline VOID
SpmiDataSyncBarrier (
  VOID
  )
{
  #if defined (MDE_CPU_AARCH64) || defined (__aarch64__)
  __asm__ volatile ("dsb sy" ::: "memory");
  #endif
}

STATIC inline UINT32
SpmiMmioRead32 (
  IN UINTN  Addr
  )
{
  return TB376FC_SPMI_MMIO_READ32 (Addr);
}

STATIC inline VOID
SpmiMmioWrite32 (
  IN UINTN   Addr,
  IN UINT32  Val
  )
{
  TB376FC_SPMI_MMIO_WRITE32 (Addr, Val);
}

STATIC BOOLEAN
SpmiConfigureArbiterLayout (
  IN UINT32  HwVersion
  )
{
  if ((HwVersion >= TB376FC_PMIC_ARB_V7_MIN) && (HwVersion < TB376FC_PMIC_ARB_V7_MAX_EXCL)) {
    mArbApidMapOff  = TB376FC_PMIC_ARB_V7_APID_MAP;
    mArbMaxApids    = TB376FC_PMIC_ARB_V7_MAX_APIDS;
    mArbObsEeStride = TB376FC_PMIC_ARB_V7_OBS_EE;
    mArbObsStride   = TB376FC_PMIC_ARB_V7_OBS_STRIDE;
    return TRUE;
  }

  if ((HwVersion >= TB376FC_PMIC_ARB_V5_MIN) && (HwVersion < TB376FC_PMIC_ARB_V7_MIN)) {
    mArbApidMapOff  = TB376FC_PMIC_ARB_V5_APID_MAP;
    mArbMaxApids    = TB376FC_PMIC_ARB_V5_MAX_APIDS;
    mArbObsEeStride = TB376FC_PMIC_ARB_V5_OBS_EE;
    mArbObsStride   = TB376FC_PMIC_ARB_V5_OBS_STRIDE;
    return TRUE;
  }

  mArbApidMapOff  = 0U;
  mArbMaxApids    = 0U;
  mArbObsEeStride = 0U;
  mArbObsStride   = 0U;
  return FALSE;
}

STATIC INT32
SpmiFindApidByPpid (
  IN UINT16  TargetPpid
  )
{
  UINT32  Apid;

  if (!mArbValid || (mSpmiCoreBase == 0U)) {
    return -1;
  }

  for (Apid = 0U; Apid < mArbMaxApids; Apid++) {
    UINT32  Off    = mArbApidMapOff + 4U * Apid;
    UINT32  RegVal;
    UINT16  Ppid;

    if ((UINT64)Off + 4ULL > TB376FC_SPMI_CORE_SIZE) {
      break;
    }

    RegVal = SpmiMmioRead32 (mSpmiCoreBase + (UINTN)Off);
    if (RegVal == 0U) {
      continue;
    }

    Ppid = (UINT16)((RegVal >> 8) & 0xFFFU);
    if (Ppid == TargetPpid) {
      return (INT32)Apid;
    }
  }

  return -1;
}

STATIC EFI_STATUS
SpmiObserverReadByte (
  IN  UINT32  Apid,
  IN  UINT8   RegOff,
  OUT UINT8   *OutByte
  )
{
  UINT64  ChOff;
  UINTN   ChBase;
  UINT32  Cmd;
  UINT32  StatusReg;
  UINT32  Iter;

  if ((OutByte == NULL) || !mSpmiMapped || !mArbValid || (mSpmiObsrvrBase == 0U)) {
    return EFI_INVALID_PARAMETER;
  }

  if (Apid >= mArbMaxApids) {
    return EFI_INVALID_PARAMETER;
  }

  ChOff = (UINT64)mArbObsEeStride * (UINT64)TB376FC_SPMI_EE +
          (UINT64)mArbObsStride * (UINT64)Apid;
  if (ChOff + 0x20ULL > TB376FC_SPMI_OBSRVR_SIZE) {
    return EFI_INVALID_PARAMETER;
  }

  ChBase = mSpmiObsrvrBase + (UINTN)ChOff;
  Cmd    = (TB376FC_PMIC_ARB_OP_EXT_READL << 27) | (((UINT32)RegOff & 0xFFU) << 4) | 0U;

  SpmiMmioWrite32 (ChBase + TB376FC_PMIC_ARB_CMD, Cmd);
  if (mSpmiObsrvrCmdHook != NULL) {
    mSpmiObsrvrCmdHook (ChBase, Apid, Cmd);
  }

  SpmiDataSyncBarrier ();

  StatusReg = 0U;
  for (Iter = 0U; Iter < TB376FC_SPMI_POLL_MAX_ITER; Iter++) {
    StatusReg = SpmiMmioRead32 (ChBase + TB376FC_PMIC_ARB_STATUS);
    if (StatusReg != 0U) {
      break;
    }
  }

  if (StatusReg == 0U) {
    return EFI_TIMEOUT;
  }

  if (((StatusReg & TB376FC_PMIC_ARB_STATUS_DONE) == 0U) ||
      ((StatusReg & TB376FC_PMIC_ARB_STATUS_ERR_MASK) != 0U))
  {
    return EFI_DEVICE_ERROR;
  }

  *OutByte = (UINT8)(SpmiMmioRead32 (ChBase + TB376FC_PMIC_ARB_RDATA0) & 0xFFU);
  return EFI_SUCCESS;
}

STATIC UINT8
KeypadDecodePressedMask (
  IN UINT8    PonSts,
  IN BOOLEAN  HasVolUp,
  IN UINT8    VolUpSts
  )
{
  UINT8  Mask = 0U;

  if ((PonSts & TB376FC_PON_RT_STS_KPDPWR_N) != 0U) {
    Mask |= TB376FC_KEYPAD_MASK_POWER;
  }

  if ((PonSts & TB376FC_PON_RT_STS_RESIN_N) != 0U) {
    Mask |= TB376FC_KEYPAD_MASK_VOL_DOWN;
  }

  if (HasVolUp && ((VolUpSts & TB376FC_GPIO_RT_STS_PIN_LVL) == 0U)) {
    Mask |= TB376FC_KEYPAD_MASK_VOL_UP;
  }

  return Mask;
}

STATIC
EFI_STATUS
EFIAPI
SpmiKeypadSampleRaw (
  OUT UINT8  *PonSts OPTIONAL,
  OUT UINT8  *VolUpSts OPTIONAL,
  OUT UINT8  *PressedMask OPTIONAL
  )
{
  EFI_STATUS  Status;
  UINT8       PonVal;
  UINT8       VolVal;
  UINT8       Mask;

  if (PonSts != NULL) {
    *PonSts = 0U;
  }

  if (VolUpSts != NULL) {
    *VolUpSts = 0U;
  }

  if (PressedMask != NULL) {
    *PressedMask = 0U;
  }

  if (!mSpmiMapped || !mArbValid || (mDiag.PonApid < 0)) {
    return EFI_NOT_FOUND;
  }

  PonVal = 0U;
  Status = SpmiObserverReadByte ((UINT32)mDiag.PonApid, TB376FC_SPMI_REG_RT_STS, &PonVal);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  mDiag.LastPonRtSts = PonVal;

  VolVal = mDiag.LastVolUpRtSts;
  if ((mDiag.VolUpApid >= 0) && mVolUpReadable) {
    Status = SpmiObserverReadByte ((UINT32)mDiag.VolUpApid, TB376FC_SPMI_REG_RT_STS, &VolVal);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    mDiag.LastVolUpRtSts = VolVal;
  }

  Mask = KeypadDecodePressedMask (PonVal, (BOOLEAN)((mDiag.VolUpApid >= 0) && mVolUpReadable), VolVal);

  if (PonSts != NULL) {
    *PonSts = PonVal;
  }

  if (VolUpSts != NULL) {
    *VolUpSts = VolVal;
  }

  if (PressedMask != NULL) {
    *PressedMask = Mask;
  }

  return EFI_SUCCESS;
}

STATIC VOID
KeypadEnqueueBit (
  IN UINT8  KeyBit
  )
{
  EFI_INPUT_KEY  Key;

  if (KeyBit == TB376FC_KEYPAD_MASK_VOL_UP) {
    Key.ScanCode    = SCAN_UP;
    Key.UnicodeChar = 0U;
  } else if (KeyBit == TB376FC_KEYPAD_MASK_VOL_DOWN) {
    Key.ScanCode    = SCAN_DOWN;
    Key.UnicodeChar = 0U;
  } else if (KeyBit == TB376FC_KEYPAD_MASK_POWER) {
    Key.ScanCode    = SCAN_NULL;
    Key.UnicodeChar = CHAR_CARRIAGE_RETURN;
  } else {
    return;
  }

  if (mKeyCount < TB376FC_KEYPAD_RING_CAPACITY) {
    mKeyRing[mKeyTail].ScanCode    = Key.ScanCode;
    mKeyRing[mKeyTail].UnicodeChar = Key.UnicodeChar;
    mKeyTail                       = (mKeyTail + 1U) % TB376FC_KEYPAD_RING_CAPACITY;
    mKeyCount++;
    mDiag.KeyEvents++;

    if ((mWaitForKeyEvent != NULL) && (gBS != NULL) && (gBS->SignalEvent != NULL)) {
      gBS->SignalEvent (mWaitForKeyEvent);
    }
  }
}

STATIC
VOID
EFIAPI
KeypadPollTimerNotify (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  STATIC CONST UINT8  KeyPriority[3] = {
    TB376FC_KEYPAD_MASK_VOL_UP,
    TB376FC_KEYPAD_MASK_VOL_DOWN,
    TB376FC_KEYPAD_MASK_POWER
  };
  UINT8               PressedMask;
  UINT8               RisingEdges;
  UINTN               Idx;

  (VOID)Event;
  (VOID)Context;

  mDiag.PollCount++;

  if (EFI_ERROR (SpmiKeypadSampleRaw (NULL, NULL, &PressedMask))) {
    return;
  }

  RisingEdges      = (UINT8)(PressedMask & (UINT8)(~mPrevPressedMask));
  mPrevPressedMask = PressedMask;

  if (RisingEdges != 0U) {
    for (Idx = 0U; Idx < 3U; Idx++) {
      UINT8  Bit = KeyPriority[Idx];
      if ((RisingEdges & Bit) != 0U) {
        KeypadEnqueueBit (Bit);
        mRepeatBit   = Bit;
        mRepeatTicks = 0U;
      }
    }

    return;
  }

  if (mRepeatBit != 0U) {
    if ((PressedMask & mRepeatBit) == 0U) {
      mRepeatBit   = 0U;
      mRepeatTicks = 0U;
    } else {
      mRepeatTicks++;
      if (mRepeatTicks >= TB376FC_KEYPAD_REPEAT_INITIAL_TICKS) {
        KeypadEnqueueBit (mRepeatBit);
        mRepeatTicks = TB376FC_KEYPAD_REPEAT_INITIAL_TICKS - TB376FC_KEYPAD_REPEAT_PERIOD_TICKS;
      }
    }
  }
}

STATIC
VOID
EFIAPI
KeypadWaitForKey (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  (VOID)Context;
  if ((mKeyCount > 0U) && (Event != NULL) && (gBS != NULL) && (gBS->SignalEvent != NULL)) {
    gBS->SignalEvent (Event);
  }
}

STATIC
EFI_STATUS
EFIAPI
KeypadReset (
  IN EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  IN BOOLEAN                         ExtendedVerification
  )
{
  EFI_TPL  OldTpl    = TPL_APPLICATION;
  BOOLEAN  RaisedTpl = FALSE;
  UINT8    LiveMask  = 0U;

  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (mDiag.InputInstalled == 0U) {
    return EFI_DEVICE_ERROR;
  }

  if ((gBS != NULL) && (gBS->RaiseTPL != NULL) && (gBS->RestoreTPL != NULL)) {
    OldTpl    = gBS->RaiseTPL (TPL_NOTIFY);
    RaisedTpl = TRUE;
  }

  mKeyHead     = 0U;
  mKeyTail     = 0U;
  mKeyCount    = 0U;
  mRepeatBit   = 0U;
  mRepeatTicks = 0U;

  if (ExtendedVerification) {
    if (EFI_ERROR (SpmiKeypadSampleRaw (NULL, NULL, &LiveMask))) {
      if (RaisedTpl) {
        gBS->RestoreTPL (OldTpl);
      }

      return EFI_DEVICE_ERROR;
    }

    mPrevPressedMask = LiveMask;
  }

  if (RaisedTpl) {
    gBS->RestoreTPL (OldTpl);
  }

  if ((mWaitForKeyEvent != NULL) && (gBS != NULL) && (gBS->CheckEvent != NULL)) {
    gBS->CheckEvent (mWaitForKeyEvent);
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
KeypadReadKeyStroke (
  IN  EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  OUT EFI_INPUT_KEY                   *Key
  )
{
  EFI_TPL  OldTpl    = TPL_APPLICATION;
  BOOLEAN  RaisedTpl = FALSE;
  BOOLEAN  Drained   = FALSE;

  if ((This == NULL) || (Key == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  if (mDiag.InputInstalled == 0U) {
    return EFI_DEVICE_ERROR;
  }

  if ((gBS != NULL) && (gBS->RaiseTPL != NULL) && (gBS->RestoreTPL != NULL)) {
    OldTpl    = gBS->RaiseTPL (TPL_NOTIFY);
    RaisedTpl = TRUE;
  }

  if (mKeyCount == 0U) {
    if (RaisedTpl) {
      gBS->RestoreTPL (OldTpl);
    }

    return EFI_NOT_READY;
  }

  Key->ScanCode    = mKeyRing[mKeyHead].ScanCode;
  Key->UnicodeChar = mKeyRing[mKeyHead].UnicodeChar;
  mKeyHead         = (mKeyHead + 1U) % TB376FC_KEYPAD_RING_CAPACITY;
  mKeyCount--;
  Drained = (BOOLEAN)(mKeyCount == 0U);

  if (RaisedTpl) {
    gBS->RestoreTPL (OldTpl);
  }

  if (Drained && (mWaitForKeyEvent != NULL) && (gBS != NULL) && (gBS->CheckEvent != NULL)) {
    gBS->CheckEvent (mWaitForKeyEvent);
  }

  return EFI_SUCCESS;
}

STATIC EFI_SIMPLE_TEXT_INPUT_PROTOCOL  mSimpleTextIn = {
  KeypadReset,
  KeypadReadKeyStroke,
  NULL
};

EFI_STATUS
EFIAPI
SpmiKeypadDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS             Status;
  EFI_CPU_ARCH_PROTOCOL  *Cpu;
  EFI_HANDLE             DiagHandle;
  EFI_HANDLE             InputHandle;
  UINT8                  InitPonSts;
  UINT8                  InitVolUpSts;

  (VOID)ImageHandle;

  if ((gBS == NULL) || (gBS->InstallMultipleProtocolInterfaces == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  mSpmiMapped            = FALSE;
  mArbValid              = FALSE;
  mVolUpReadable         = FALSE;
  mArbApidMapOff         = 0U;
  mArbMaxApids           = 0U;
  mArbObsEeStride        = 0U;
  mArbObsStride          = 0U;
  mWaitForKeyEvent       = NULL;
  mPollTimerEvent        = NULL;
  mKeyHead               = 0U;
  mKeyTail               = 0U;
  mKeyCount              = 0U;
  mPrevPressedMask       = 0U;
  mRepeatBit             = 0U;
  mRepeatTicks           = 0U;
  mSimpleTextIn.WaitForKey = NULL;

  mDiag.Version        = TB376FC_SPMI_KEYPAD_DIAG_VERSION;
  mDiag.HwVersion      = 0U;
  mDiag.PonApid        = -1;
  mDiag.VolUpApid      = -1;
  mDiag.LastPonRtSts   = 0U;
  mDiag.LastVolUpRtSts = 0U;
  mDiag.InputInstalled = 0U;
  mDiag.Reserved       = 0U;
  mDiag.PollCount      = 0U;
  mDiag.KeyEvents      = 0U;
  mDiag.SampleRaw      = SpmiKeypadSampleRaw;

  DiagHandle = NULL;
  Status     = gBS->InstallMultipleProtocolInterfaces (
                      &DiagHandle,
                      &mSpmiKeypadDiagGuid,
                      &mDiag,
                      NULL
                      );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (gBS->LocateProtocol == NULL) {
    return EFI_SUCCESS;
  }

  Cpu    = NULL;
  Status = gBS->LocateProtocol (&gEfiCpuArchProtocolGuid, NULL, (VOID **)&Cpu);
  if (EFI_ERROR (Status) || (Cpu == NULL) || (Cpu->SetMemoryAttributes == NULL)) {
    return EFI_SUCCESS;
  }

  Status = Cpu->SetMemoryAttributes (
                  Cpu,
                  TB376FC_SPMI_CORE_PHYS_BASE,
                  TB376FC_SPMI_CORE_SIZE,
                  EFI_MEMORY_UC | EFI_MEMORY_XP
                  );
  if (EFI_ERROR (Status)) {
    return EFI_SUCCESS;
  }

  Status = Cpu->SetMemoryAttributes (
                  Cpu,
                  TB376FC_SPMI_OBSRVR_PHYS_BASE,
                  TB376FC_SPMI_OBSRVR_SIZE,
                  EFI_MEMORY_UC | EFI_MEMORY_XP
                  );
  if (EFI_ERROR (Status)) {
    return EFI_SUCCESS;
  }

  if ((mSpmiCoreBase == 0U) || (mSpmiObsrvrBase == 0U)) {
    return EFI_SUCCESS;
  }

  mSpmiMapped     = TRUE;
  mDiag.HwVersion = SpmiMmioRead32 (mSpmiCoreBase + TB376FC_PMIC_ARB_VERSION_OFF);
  mArbValid       = SpmiConfigureArbiterLayout (mDiag.HwVersion);
  if (!mArbValid) {
    return EFI_SUCCESS;
  }

  mDiag.PonApid   = SpmiFindApidByPpid (TB376FC_SPMI_PPID_PON);
  mDiag.VolUpApid = SpmiFindApidByPpid (TB376FC_SPMI_PPID_VOL_UP);
  if (mDiag.PonApid < 0) {
    return EFI_SUCCESS;
  }

  InitPonSts = 0U;
  Status     = SpmiObserverReadByte ((UINT32)mDiag.PonApid, TB376FC_SPMI_REG_RT_STS, &InitPonSts);
  if (EFI_ERROR (Status)) {
    return EFI_SUCCESS;
  }

  mDiag.LastPonRtSts = InitPonSts;

  InitVolUpSts = 0U;
  if (mDiag.VolUpApid >= 0) {
    if (!EFI_ERROR (SpmiObserverReadByte ((UINT32)mDiag.VolUpApid, TB376FC_SPMI_REG_RT_STS, &InitVolUpSts))) {
      mVolUpReadable       = TRUE;
      mDiag.LastVolUpRtSts = InitVolUpSts;
    }
  }

  mPrevPressedMask = KeypadDecodePressedMask (InitPonSts, mVolUpReadable, InitVolUpSts);

  if ((gBS->CreateEvent == NULL) || (gBS->SetTimer == NULL)) {
    return EFI_SUCCESS;
  }

  Status = gBS->CreateEvent (
                  EVT_NOTIFY_WAIT,
                  TPL_NOTIFY,
                  KeypadWaitForKey,
                  NULL,
                  &mWaitForKeyEvent
                  );
  if (EFI_ERROR (Status) || (mWaitForKeyEvent == NULL)) {
    mWaitForKeyEvent = NULL;
    return EFI_SUCCESS;
  }

  Status = gBS->CreateEvent (
                  EVT_TIMER | EVT_NOTIFY_SIGNAL,
                  TPL_NOTIFY,
                  KeypadPollTimerNotify,
                  NULL,
                  &mPollTimerEvent
                  );
  if (EFI_ERROR (Status) || (mPollTimerEvent == NULL)) {
    if (gBS->CloseEvent != NULL) {
      gBS->CloseEvent (mWaitForKeyEvent);
    }

    mWaitForKeyEvent = NULL;
    mPollTimerEvent  = NULL;
    return EFI_SUCCESS;
  }

  Status = gBS->SetTimer (
                  mPollTimerEvent,
                  TimerPeriodic,
                  TB376FC_KEYPAD_POLL_PERIOD_100NS
                  );
  if (EFI_ERROR (Status)) {
    if (gBS->CloseEvent != NULL) {
      gBS->CloseEvent (mPollTimerEvent);
      gBS->CloseEvent (mWaitForKeyEvent);
    }

    mPollTimerEvent  = NULL;
    mWaitForKeyEvent = NULL;
    return EFI_SUCCESS;
  }

  mSimpleTextIn.WaitForKey = mWaitForKeyEvent;
  InputHandle              = NULL;
  Status                   = gBS->InstallMultipleProtocolInterfaces (
                                    &InputHandle,
                                    &gEfiDevicePathProtocolGuid,
                                    &mKeypadDevicePath,
                                    &gEfiSimpleTextInProtocolGuid,
                                    &mSimpleTextIn,
                                    NULL
                                    );
  if (EFI_ERROR (Status)) {
    gBS->SetTimer (mPollTimerEvent, TimerCancel, 0U);
    if (gBS->CloseEvent != NULL) {
      gBS->CloseEvent (mPollTimerEvent);
      gBS->CloseEvent (mWaitForKeyEvent);
    }

    mPollTimerEvent          = NULL;
    mWaitForKeyEvent         = NULL;
    mSimpleTextIn.WaitForKey = NULL;
    return EFI_SUCCESS;
  }

  mDiag.InputInstalled = 1U;

  if (SystemTable != NULL) {
    SystemTable->ConsoleInHandle = InputHandle;
    SystemTable->ConIn           = &mSimpleTextIn;

    if ((gBS->CalculateCrc32 != NULL) && (SystemTable->Hdr.HeaderSize >= sizeof (EFI_TABLE_HEADER))) {
      UINT32  Crc = 0U;
      SystemTable->Hdr.CRC32 = 0U;
      if (!EFI_ERROR (gBS->CalculateCrc32 (SystemTable, SystemTable->Hdr.HeaderSize, &Crc))) {
        SystemTable->Hdr.CRC32 = Crc;
      }
    }
  }

  return EFI_SUCCESS;
}
