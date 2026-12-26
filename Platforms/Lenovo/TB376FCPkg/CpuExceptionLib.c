/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/CpuExceptionHandlerLib.h>
#include "SafeDisplay.h"
#include "BootMarker.h"

typedef struct {
  UINT64    Regs[31]; /* X0..X28, FP (X29), LR (X30) */
  UINT64    Sp;       /* Interrupted SP */
  UINT64    Elr;      /* ELR_EL1 */
  UINT64    Spsr;     /* SPSR_EL1 */
  UINT64    Esr;      /* ESR_EL1 */
  UINT64    Far;      /* FAR_EL1 */
} TB376FC_EXC_FRAME;

STATIC_ASSERT (sizeof (TB376FC_EXC_FRAME) == 288U, "TB376FC_EXC_FRAME must be 288 bytes (16-byte aligned)");

#ifndef TB376FC_EXC_SAFE_FB_BASE
#define TB376FC_EXC_SAFE_FB_BASE  ((volatile UINT8 *)(UINTN)TB376FC_SAFE_FB_BASE)
#endif

#ifndef TB376FC_EXC_RAW_FB_BASE
#define TB376FC_EXC_RAW_FB_BASE   ((volatile UINT8 *)(UINTN)TB376FC_RAW_FB_BASE)
#endif

#ifndef TB376FC_DEADLOOP_ACTION
#define TB376FC_DEADLOOP_ACTION()  CpuDeadLoop ()
#endif

#ifndef TB376FC_HOST_TEST
VOID
EFIAPI
Tb376fcInstallCpuVectors (
  VOID
  );
#endif

volatile UINT8  *mExcSafeWindow = TB376FC_EXC_SAFE_FB_BASE;
volatile UINT8  *mExcRawBase    = TB376FC_EXC_RAW_FB_BASE;

STATIC EFI_CPU_INTERRUPT_HANDLER  mHandlers[MAX_AARCH64_EXCEPTION + 1];
STATIC volatile UINT32            mInPanic;

STATIC VOID
ZeroSystemContextAArch64 (
  OUT EFI_SYSTEM_CONTEXT_AARCH64  *Ctx
  )
{
  volatile UINT64  *Words;
  UINTN            Idx;

  Words = (volatile UINT64 *)Ctx;
  for (Idx = 0U; Idx < sizeof (EFI_SYSTEM_CONTEXT_AARCH64) / sizeof (UINT64); Idx++) {
    Words[Idx] = 0ULL;
  }
}

STATIC VOID
PopulateSystemContextFromFrame (
  OUT EFI_SYSTEM_CONTEXT_AARCH64  *Ctx,
  IN  CONST TB376FC_EXC_FRAME     *Frame
  )
{
  ZeroSystemContextAArch64 (Ctx);

  Ctx->X0   = Frame->Regs[0];
  Ctx->X1   = Frame->Regs[1];
  Ctx->X2   = Frame->Regs[2];
  Ctx->X3   = Frame->Regs[3];
  Ctx->X4   = Frame->Regs[4];
  Ctx->X5   = Frame->Regs[5];
  Ctx->X6   = Frame->Regs[6];
  Ctx->X7   = Frame->Regs[7];
  Ctx->X8   = Frame->Regs[8];
  Ctx->X9   = Frame->Regs[9];
  Ctx->X10  = Frame->Regs[10];
  Ctx->X11  = Frame->Regs[11];
  Ctx->X12  = Frame->Regs[12];
  Ctx->X13  = Frame->Regs[13];
  Ctx->X14  = Frame->Regs[14];
  Ctx->X15  = Frame->Regs[15];
  Ctx->X16  = Frame->Regs[16];
  Ctx->X17  = Frame->Regs[17];
  Ctx->X18  = Frame->Regs[18];
  Ctx->X19  = Frame->Regs[19];
  Ctx->X20  = Frame->Regs[20];
  Ctx->X21  = Frame->Regs[21];
  Ctx->X22  = Frame->Regs[22];
  Ctx->X23  = Frame->Regs[23];
  Ctx->X24  = Frame->Regs[24];
  Ctx->X25  = Frame->Regs[25];
  Ctx->X26  = Frame->Regs[26];
  Ctx->X27  = Frame->Regs[27];
  Ctx->X28  = Frame->Regs[28];
  Ctx->FP   = Frame->Regs[29];
  Ctx->LR   = Frame->Regs[30];
  Ctx->SP   = Frame->Sp;

  Ctx->ELR  = Frame->Elr;
  Ctx->SPSR = Frame->Spsr;
  Ctx->FPSR = 0ULL;
  Ctx->ESR  = Frame->Esr;
  Ctx->FAR  = Frame->Far;
}

STATIC VOID
WriteBackFrameFromSystemContext (
  OUT TB376FC_EXC_FRAME                *Frame,
  IN  CONST EFI_SYSTEM_CONTEXT_AARCH64 *Ctx
  )
{
  Frame->Regs[0]  = Ctx->X0;
  Frame->Regs[1]  = Ctx->X1;
  Frame->Regs[2]  = Ctx->X2;
  Frame->Regs[3]  = Ctx->X3;
  Frame->Regs[4]  = Ctx->X4;
  Frame->Regs[5]  = Ctx->X5;
  Frame->Regs[6]  = Ctx->X6;
  Frame->Regs[7]  = Ctx->X7;
  Frame->Regs[8]  = Ctx->X8;
  Frame->Regs[9]  = Ctx->X9;
  Frame->Regs[10] = Ctx->X10;
  Frame->Regs[11] = Ctx->X11;
  Frame->Regs[12] = Ctx->X12;
  Frame->Regs[13] = Ctx->X13;
  Frame->Regs[14] = Ctx->X14;
  Frame->Regs[15] = Ctx->X15;
  Frame->Regs[16] = Ctx->X16;
  Frame->Regs[17] = Ctx->X17;
  Frame->Regs[18] = Ctx->X18;
  Frame->Regs[19] = Ctx->X19;
  Frame->Regs[20] = Ctx->X20;
  Frame->Regs[21] = Ctx->X21;
  Frame->Regs[22] = Ctx->X22;
  Frame->Regs[23] = Ctx->X23;
  Frame->Regs[24] = Ctx->X24;
  Frame->Regs[25] = Ctx->X25;
  Frame->Regs[26] = Ctx->X26;
  Frame->Regs[27] = Ctx->X27;
  Frame->Regs[28] = Ctx->X28;
  Frame->Regs[29] = Ctx->FP;
  Frame->Regs[30] = Ctx->LR;
  Frame->Sp       = Ctx->SP;
  Frame->Elr      = Ctx->ELR;
  Frame->Spsr     = Ctx->SPSR;
  Frame->Esr      = Ctx->ESR;
  Frame->Far      = Ctx->FAR;
}

VOID
EFIAPI
Tb376fcHandleCpuException (
  IN     UINT64             Slot,
  IN OUT TB376FC_EXC_FRAME  *Frame
  )
{
  EFI_EXCEPTION_TYPE         Type;
  EFI_CPU_INTERRUPT_HANDLER  Handler;

  Type    = (EFI_EXCEPTION_TYPE)(Slot & 3ULL);
  Handler = (Type >= 0 && Type <= MAX_AARCH64_EXCEPTION) ? mHandlers[Type] : NULL;

  if (Handler != NULL && Frame != NULL) {
    EFI_SYSTEM_CONTEXT_AARCH64  ArchCtx;
    EFI_SYSTEM_CONTEXT          SysCtx;

    PopulateSystemContextFromFrame (&ArchCtx, Frame);
    SysCtx.SystemContextAArch64 = &ArchCtx;
    Handler (Type, SysCtx);
    WriteBackFrameFromSystemContext (Frame, &ArchCtx);
    return;
  }

  if (mInPanic == 0U) {
    mInPanic = 1U;

    if (mExcSafeWindow != NULL) {
      if (Frame != NULL) {
        Tb376fcRenderPanicPanel (
          mExcSafeWindow,
          Slot,
          Frame->Esr,
          Frame->Elr,
          Frame->Far,
          Frame->Sp,
          Frame->Regs[30],
          Frame->Regs[0],
          Frame->Regs[1]
          );
      } else {
        Tb376fcRenderPanicPanel (mExcSafeWindow, Slot, 0ULL, 0ULL, 0ULL, 0ULL, 0ULL, 0ULL, 0ULL);
      }
    }

    if (mExcRawBase != NULL) {
      Tb376fcStageMarker (mExcRawBase, 0xFF0000U);
      #if defined (MDE_CPU_AARCH64) || defined (__aarch64__)
      __asm__ volatile ("dsb sy" ::: "memory");
      #endif
    }
  }

  TB376FC_DEADLOOP_ACTION ();
}

EFI_STATUS
EFIAPI
InitializeCpuExceptionHandlers (
  IN EFI_VECTOR_HANDOFF_INFO  *VectorInfo OPTIONAL
  )
{
  (VOID)VectorInfo;
  mInPanic = 0U;

  #ifndef TB376FC_HOST_TEST
  Tb376fcInstallCpuVectors ();
  #endif

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
InitializeSeparateExceptionStacks (
  IN     VOID   *Buffer,
  IN OUT UINTN  *BufferSize
  )
{
  (VOID)Buffer;
  (VOID)BufferSize;
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
RegisterCpuInterruptHandler (
  IN EFI_EXCEPTION_TYPE         InterruptType,
  IN EFI_CPU_INTERRUPT_HANDLER  InterruptHandler
  )
{
  if (InterruptType < 0 || InterruptType > MAX_AARCH64_EXCEPTION) {
    return EFI_UNSUPPORTED;
  }

  if (InterruptHandler == NULL && mHandlers[InterruptType] == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (InterruptHandler != NULL && mHandlers[InterruptType] != NULL) {
    return EFI_ALREADY_STARTED;
  }

  mHandlers[InterruptType] = InterruptHandler;
  return EFI_SUCCESS;
}

VOID
EFIAPI
DumpCpuContext (
  IN EFI_EXCEPTION_TYPE  ExceptionType,
  IN EFI_SYSTEM_CONTEXT  SystemContext
  )
{
  CONST EFI_SYSTEM_CONTEXT_AARCH64  *Ctx;

  Ctx = SystemContext.SystemContextAArch64;
  if (mExcSafeWindow != NULL && Ctx != NULL) {
    Tb376fcRenderPanicPanel (
      mExcSafeWindow,
      (UINT64)(UINTN)ExceptionType,
      Ctx->ESR,
      Ctx->ELR,
      Ctx->FAR,
      Ctx->SP,
      Ctx->LR,
      Ctx->X0,
      Ctx->X1
      );
  }
}
