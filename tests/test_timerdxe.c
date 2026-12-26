/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#define ARM_TIMER_HOST_TEST
#include "TimerHostMock.h"
#include <stdio.h>
#include <stdarg.h>
jmp_buf fail_jump;
UINT64 host_count, host_step, host_compare;
UINT32 host_freq;
UINTN host_ctrl, host_reads, host_arms;
int gHardwareInterruptProtocolGuid, gEfiTimerArchProtocolGuid;
static EFI_STATUS injected;
static unsigned calls;
static EFI_TPL raise_tpl(EFI_TPL t) { return t; }
static void restore_tpl(EFI_TPL t) { (void)t; }
static EFI_STATUS reg_irq(EFI_HARDWARE_INTERRUPT_PROTOCOL *p, UINTN s, IRQ_HANDLER h) { (void)p; (void)s; (void)h; return injected; }
static EFI_STATUS eoi(EFI_HARDWARE_INTERRUPT_PROTOCOL *p, UINTN s) { (void)p; (void)s; return injected; }
static EFI_HARDWARE_INTERRUPT_PROTOCOL irq = {reg_irq, eoi};
static EFI_STATUS locate(void *g, void *r, void **p) { (void)g; (void)r; *p=&irq; return injected; }
static EFI_STATUS install(EFI_HANDLE *h, ...) { (void)h; return injected; }
static EFI_STATUS event(unsigned a, EFI_TPL b, void (*c)(EFI_EVENT,void *), void *d, EFI_EVENT *e) { (void)a; (void)b; (void)c; (void)d; *e=(void *)1; return injected; }
static EFI_STATUS close_event(EFI_EVENT e) { (void)e; return injected; }
static HOST_BS bs={raise_tpl,restore_tpl,locate,install,event,close_event};
HOST_BS *gBS=&bs;
#include "ArmPkg/Drivers/TimerDxe/TimerDxe.c"
#include "ArmPkg/Library/ArmArchTimerLib/ArmArchTimerLib.c"
static void reset(void) {
  host_count=0; host_step=1; host_compare=0; host_freq=1000000;
  host_ctrl=0; host_reads=0; host_arms=0; injected=0; calls=0;
  mTimerPeriod=0; mTimerTicks=0; mElapsedPeriod=1; mTimerGeneration=0;
  mTimerExited=FALSE; mTimerError=0; mTimerNotifyFunction=NULL; gInterrupt=&irq;
}
static void notify(UINT64 n) { assert(n>0); calls++; }
static void cancel(UINT64 n) { notify(n); assert(TimerDriverSetTimerPeriod(&gTimer,0)==0); }
static void replace(UINT64 n) { notify(n); assert(TimerDriverSetTimerPeriod(&gTimer,100)==0); }
static void exit_notify(UINT64 n) { notify(n); ExitBootServicesEvent(NULL,NULL); }
#define FAILS(expr) do { if (setjmp(fail_jump)==0) { (void)(expr); assert(!"expected fail-stop"); } } while (0)
int main(void) {
  reset(); assert(NanoSecondDelay(1000)==1000); assert(MicroSecondDelay(1)==1);
  assert(MulDivWithRounding(UINTPTR_MAX,1,1,FALSE)==UINTPTR_MAX);
  assert(MulDivWithRounding(1,1,1000000,TRUE)==1);
  FAILS(MulDivWithRounding(UINTPTR_MAX,2,1,FALSE));
  FAILS(MulDivWithRounding(1,1,0,FALSE));
  reset(); host_freq=0; FAILS(NanoSecondDelay(1)); assert(host_reads==0);
  reset(); host_step=0; FAILS(NanoSecondDelay(1)); assert(host_reads==1000001);
  reset(); host_count=(UINT64_C(1)<<56)-2; assert(NanoSecondDelay(4000)==4000);
  reset(); host_count=UINT64_MAX-2; assert(NanoSecondDelay(4000)==4000);
  reset(); host_step=UINT64_MAX; FAILS(NanoSecondDelay(4000));
  reset(); assert(TimerDriverSetTimerPeriod(&gTimer,1)==0); assert(mTimerTicks==1);
  UINT64 old=mTimerPeriod; host_freq=0;
  assert(TimerDriverSetTimerPeriod(&gTimer,100)==EFI_DEVICE_ERROR); assert(mTimerPeriod==old);
  host_freq=UINT32_MAX; assert(TimerDriverSetTimerPeriod(&gTimer,UINT64_MAX)==EFI_INVALID_PARAMETER);
  reset(); host_count=UINT64_MAX-2; assert(TimerDriverSetTimerPeriod(&gTimer,100)==0); assert(host_compare==7);
  host_count=8; host_ctrl|=4; mTimerNotifyFunction=notify;
  TimerInterruptHandler(1,NULL); assert(calls==1); assert(host_compare==17);
  reset(); assert(TimerDriverSetTimerPeriod(&gTimer,1)==0); host_count=UINT64_C(1000000000000); host_ctrl|=4;
  TimerInterruptHandler(1,NULL); assert(host_compare>UINT64_C(1000000000000));
  reset(); assert(TimerDriverSetTimerPeriod(&gTimer,100)==0); mTimerNotifyFunction=cancel; host_ctrl|=4;
  UINTN arms=host_arms; TimerInterruptHandler(1,NULL); assert(calls==1 && host_arms==arms && mTimerTicks==0);
  TimerInterruptHandler(1,NULL); assert(calls==1 && host_arms==arms);
  reset(); assert(TimerDriverSetTimerPeriod(&gTimer,100)==0); mTimerNotifyFunction=replace; host_ctrl|=4;
  arms=host_arms; TimerInterruptHandler(1,NULL); assert(host_arms==arms+1);
  reset(); assert(TimerDriverSetTimerPeriod(&gTimer,100)==0); mTimerNotifyFunction=exit_notify; host_ctrl|=4;
  arms=host_arms; TimerInterruptHandler(1,NULL); assert(host_arms==arms && mTimerExited);
  assert(TimerDriverSetTimerPeriod(&gTimer,100)==EFI_UNSUPPORTED);
  reset(); assert(TimerDriverSetTimerPeriod(&gTimer,100)==0); injected=EFI_DEVICE_ERROR; host_ctrl|=4;
  TimerInterruptHandler(1,NULL); UINT64 period=1; assert(TimerDriverGetTimerPeriod(&gTimer,&period)==EFI_DEVICE_ERROR && period==0);
  reset(); assert(TimerDriverSetTimerPeriod(&gTimer,100)==0); mElapsedPeriod=UINT64_MAX; host_ctrl|=4;
  TimerInterruptHandler(1,NULL); assert(mTimerError==EFI_DEVICE_ERROR && mTimerPeriod==0);
  reset(); injected=EFI_DEVICE_ERROR; assert(TimerInitialize(NULL,NULL)==EFI_DEVICE_ERROR); assert(mTimerTicks==0);
  reset(); host_freq=UINT32_MAX;
  assert(TimerDriverSetTimerPeriod(&gTimer,10000000)==0); assert(mTimerTicks==UINT32_MAX);
  reset(); host_freq=1;
  assert(TimerDriverSetTimerPeriod(&gTimer,UINT64_C(100000000000000))==0); assert(mTimerTicks==10000000);
  reset(); host_freq=1;
  assert(TimerDriverSetTimerPeriod(&gTimer,100)==0); assert(mTimerTicks==1);
  reset(); assert(TimerDriverSetTimerPeriod(&gTimer,100)==0); host_count=0; host_ctrl|=4;
  TimerInterruptHandler(1,NULL); assert(mTimerPeriod==0 && mTimerError==EFI_DEVICE_ERROR);
  reset(); host_freq=UINT32_MAX;
  FAILS(NanoSecondDelay(UINTPTR_MAX));
  reset(); host_freq=1; FAILS(GetTimeInNanoSecond(UINT64_MAX));
  reset(); assert(NanoSecondDelay(0)==0); assert(host_reads==1);
  puts("production counter/timer host tests passed");
  return 0;
}
