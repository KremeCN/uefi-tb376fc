/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef TIMER_HOST_MOCK_H
#define TIMER_HOST_MOCK_H
#include <stdint.h>
#include <stddef.h>
#include <assert.h>
#include <setjmp.h>
#define STATIC static
#define VOID void
#define IN
#define OUT
#define OPTIONAL
#define EFIAPI
#define TRUE 1
#define FALSE 0
#define MAX_UINT64 UINT64_MAX
#define MAX_UINTN UINTPTR_MAX
#define MIN(a,b) ((a)<(b)?(a):(b))
#define DEBUG(a) ((void)0)
#define DEBUG_ERROR 1
#define EFI_SUCCESS 0
#define EFI_INVALID_PARAMETER 2
#define EFI_UNSUPPORTED 3
#define EFI_DEVICE_ERROR 7
#define EFI_ALREADY_STARTED 20
#define EFI_ERROR(s) ((s)!=0)
#define TPL_HIGH_LEVEL 31
#define TPL_NOTIFY 16
#define EVT_SIGNAL_EXIT_BOOT_SERVICES 1
#define ARM_ARCH_TIMER_ISTATUS 4
#define ARM_ARCH_TIMER_IMASK 2
#define ARM_ARCH_TIMER_ENABLE 1
#define GICV5_ARCH_TIMER_SEC_INTID 1
#define GICV5_ARCH_TIMER_INTID 2
#define GICV5_ARCH_TIMER_HYP_INTID 3
#define GICV5_ARCH_TIMER_VIRT_INTID 4
#define PcdGet32(p) 1U
#define FixedPcdGet32(p) 10000U
typedef uint64_t UINT64;
typedef uintptr_t UINTN;
typedef uint32_t UINT32;
typedef int BOOLEAN;
typedef int EFI_STATUS;
typedef unsigned EFI_TPL;
typedef void *EFI_EVENT;
typedef void *EFI_HANDLE;
typedef void *EFI_SYSTEM_CONTEXT;
typedef void EFI_SYSTEM_TABLE;
typedef UINTN HARDWARE_INTERRUPT_SOURCE;
typedef void (*EFI_TIMER_NOTIFY)(UINT64);
typedef void (*IRQ_HANDLER)(HARDWARE_INTERRUPT_SOURCE, EFI_SYSTEM_CONTEXT);
typedef struct EFI_TIMER_ARCH_PROTOCOL EFI_TIMER_ARCH_PROTOCOL;
struct EFI_TIMER_ARCH_PROTOCOL {
  EFI_STATUS (*RegisterHandler)(EFI_TIMER_ARCH_PROTOCOL *, EFI_TIMER_NOTIFY);
  EFI_STATUS (*SetTimerPeriod)(EFI_TIMER_ARCH_PROTOCOL *, UINT64);
  EFI_STATUS (*GetTimerPeriod)(EFI_TIMER_ARCH_PROTOCOL *, UINT64 *);
  EFI_STATUS (*GenerateSoftInterrupt)(EFI_TIMER_ARCH_PROTOCOL *);
};
typedef struct EFI_HARDWARE_INTERRUPT_PROTOCOL EFI_HARDWARE_INTERRUPT_PROTOCOL;
struct EFI_HARDWARE_INTERRUPT_PROTOCOL {
  EFI_STATUS (*RegisterInterruptSource)(EFI_HARDWARE_INTERRUPT_PROTOCOL *, UINTN, IRQ_HANDLER);
  EFI_STATUS (*EndOfInterrupt)(EFI_HARDWARE_INTERRUPT_PROTOCOL *, UINTN);
};
typedef struct {
  EFI_TPL (*RaiseTPL)(EFI_TPL);
  void (*RestoreTPL)(EFI_TPL);
  EFI_STATUS (*LocateProtocol)(void *, void *, void **);
  EFI_STATUS (*InstallMultipleProtocolInterfaces)(EFI_HANDLE *, ...);
  EFI_STATUS (*CreateEvent)(unsigned, EFI_TPL, void (*)(EFI_EVENT, void *), void *, EFI_EVENT *);
  EFI_STATUS (*CloseEvent)(EFI_EVENT);
} HOST_BS;
extern HOST_BS *gBS;
extern int gHardwareInterruptProtocolGuid, gEfiTimerArchProtocolGuid;
extern jmp_buf fail_jump;
extern UINT64 host_count, host_step, host_compare;
extern UINT32 host_freq;
extern UINTN host_ctrl, host_reads, host_arms;
static inline void CpuDeadLoop(void) { longjmp(fail_jump, 1); }
static inline void CpuPause(void) {}
static inline UINT64 MultU64x64(UINT64 a, UINT64 b) { return a*b; }
static inline UINT64 DivU64x64Remainder(UINT64 a, UINT64 b, UINT64 *r) { *r=a%b; return a/b; }
static inline UINT32 ArmGenericTimerGetTimerFreq(void) { return host_freq; }
static inline UINT64 ArmGenericTimerGetSystemCount(void) { UINT64 c=host_count; host_count+=host_step; host_reads++; return c; }
static inline void ArmGenericTimerDisableTimer(void) { host_ctrl &= ~1U; }
static inline void ArmGenericTimerEnableTimer(void) { host_ctrl |= 1; host_arms++; }
static inline void ArmGenericTimerReenableTimer(void) { ArmGenericTimerEnableTimer(); }
static inline void ArmGenericTimerSetCompareVal(UINT64 c) { host_compare=c; }
static inline UINT64 ArmGenericTimerGetCompareVal(void) { return host_compare; }
static inline UINTN ArmGenericTimerGetTimerCtrlReg(void) { return host_ctrl; }
static inline void ArmGenericTimerSetTimerCtrlReg(UINTN c) { host_ctrl=c; }
static inline void ArmInstructionSynchronizationBarrier(void) {}
static inline int ArmIsArchTimerImplemented(void) { return 1; }
static inline int ArmHasGicV5SystemRegisters(void) { return 0; }
#endif
