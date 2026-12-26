/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifdef MINIMAL_SEC_CONTRACT_BUILD
#include "MinimalSecContract.h"
#else
#define MINIMAL_SEC_ENTRY_RVA 0
#define MINIMAL_SEC_IMAGE_SIZE 0
#endif
.text
.align 2
.global _ModuleEntryPoint
.type _ModuleEntryPoint, %function
_ModuleEntryPoint:
  mrs x9, CurrentEL
  cmp x9, #4
  b.ne .Lbad
  mrs x9, sctlr_el1
  mov x10, #0x1005
  tst x9, x10
  b.ne .Lbad
  mrs x9, daif
  and x9, x9, #0x3c0
  cmp x9, #0x3c0
  b.ne .Lbad
  cbz x0, .Lbad
  tst x0, #7
  b.ne .Lbad
  ldp x9, x10, [x0]
  cbz x9, .Lbad
  cbz x10, .Lbad
  adds x11, x9, x10
  b.cs .Lbad
  cmp x0, x9
  b.lo .Lbad
  adds x15, x0, #480
  b.cs .Lbad
  cmp x15, x11
  b.hi .Lbad
  ldp x12, x13, [x0, #32]
  cbz x13, .Lbad
  cmp x12, x9
  b.lo .Lbad
  adds x14, x12, x13
  b.cs .Lbad
  cmp x14, x11
  b.hi .Lbad
  tst x14, #15
  b.ne .Lbad
  cmp x0, x14
  b.hs .Lcontext_safe
  cmp x12, x15
  b.lo .Lbad
.Lcontext_safe:
  // Bootstrap checks authorize only the private stack, not trace or production.
  // x9/x11: Image bounds; x12/x14: stack bounds; x15: context end.
  orr x10, x12, x13
  tst x10, #0xfff
  b.ne .Lbad
  cmp x13, #16, lsl #12
  b.lo .Lbad
  ldp x16, x17, [x0, #16]
  adds x16, x9, x16
  b.cs .Lbad
  adds x17, x16, x17
  b.cs .Lbad
  cmp x16, x9
  b.lo .Lbad
  cmp x17, x11
  b.hi .Lbad
  cmp x12, x17
  b.hs .Larena_safe
  cmp x16, x14
  b.lo .Lbad
.Larena_safe:
  // FV and trace must also be disjoint from the bootstrap stack.
  ldp x16, x17, [x0, #48]
  adds x17, x16, x17
  b.cs .Lbad
  cmp x12, x17
  b.hs .Lfv_safe
  cmp x16, x14
  b.lo .Lbad
.Lfv_safe:
  ldr x16, [x0, #64]
  adds x17, x16, #32
  b.cs .Lbad
  cmp x12, x17
  b.hs .Ltrace_safe
  cmp x16, x14
  b.lo .Lbad
.Ltrace_safe:
  ldp x16, x17, [x0, #104]
  cbz x17, .Lbad
  cmp x16, x9
  b.lo .Lbad
  adds x17, x16, x17
  b.cs .Lbad
  cmp x17, x11
  b.hi .Lbad
  adr x10, _ModuleEntryPoint
  cmp x10, x16
  b.lo .Lbad
  adr x10, MinimalSecValidateEntry
  cmp x10, x16
  b.lo .Lbad
  add x10, x10, #4
  cmp x10, x17
  b.hi .Lbad
  adr x10, MinimalSecVectors
  add x10, x10, #0x800
  cmp x10, x17
  b.hi .Lbad
  ldr x10, [x0, #216]
  cmp x10, #16
  b.hi .Lbad
  add x10, x10, #7
  add x15, x0, #104
.Lrange_check:
  ldp x16, x17, [x15], #16
  cbz x17, .Lrange_next
  adds x17, x16, x17
  b.cs .Lbad
  cmp x12, x17
  b.hs .Lrange_next
  cmp x16, x14
  b.lo .Lbad
.Lrange_next:
  subs x10, x10, #1
  // ExternalCount lies between Initrd and External; skip that word.
  add x16, x0, #216
  cmp x15, x16
  b.ne .Lrange_continue
  add x15, x15, #8
.Lrange_continue:
  cbnz x10, .Lrange_check
  adr x16, _ModuleEntryPoint
  adr x17, MinimalSecVectors
  add x17, x17, #0x800
  cmp x12, x17
  b.hs .Lranges_safe
  cmp x16, x14
  b.lo .Lbad
.Lranges_safe:
  // Fixed-width immediates are bound and checked against the final PE by the
  // platform two-pass build. A normal/unbound build cannot authorize a write.
.global MinimalSecContractStart
MinimalSecContractStart:
  movz x10, #(MINIMAL_SEC_ENTRY_RVA & 0xffff)
  movk x10, #((MINIMAL_SEC_ENTRY_RVA >> 16) & 0xffff), lsl #16
  cbz x10, .Lbad
  adr x16, _ModuleEntryPoint
  subs x16, x16, x10
  b.lo .Lbad
  ldr x17, [x0, #104]
  cmp x16, x17
  b.ne .Lbad
  movz x10, #(MINIMAL_SEC_IMAGE_SIZE & 0xffff)
  movk x10, #((MINIMAL_SEC_IMAGE_SIZE >> 16) & 0xffff), lsl #16
  cbz x10, .Lbad
  ldr x17, [x0, #112]
  cmp x10, x17
  b.ne .Lbad
.global MinimalSecContractEnd
MinimalSecContractEnd:
  mov x16, sp
  mrs x17, vbar_el1
  mov sp, x14
  stp x0, x30, [sp, #-32]!
  stp x16, x17, [sp, #16]
  bl MinimalSecValidateEntry
  mov x9, x0
  ldp x0, x30, [sp]
  cmp x9, #2
  b.eq .Lcheckpoint
  cbz x9, .Lproduction
  ldp x16, x17, [sp, #16]
  mov sp, x16
  mov x0, x9
  ret
.Lcheckpoint:
  adr x9, MinimalSecVectors
  msr vbar_el1, x9
  isb
.Lcheckpoint_observed:
  // Local 32-byte record: tag, actual PC, private SP, installed VBAR.
  // Not a build/run identity, S0-S3 publication, or proof of caller return.
  ldr x10, [x0, #64]
  mov x11, #0x4350
  movk x11, #0x0001, lsl #16
  adr x12, .Lcheckpoint_observed
  mov x13, sp
  mrs x14, vbar_el1
  stp x12, x13, [x10, #8]
  str x14, [x10, #24]
  str x11, [x10]
  ldp x16, x17, [sp, #16]
  msr vbar_el1, x17
  isb
  mov sp, x16
  mov x0, #2
  ret
.Lproduction:
  add sp, sp, #32
  adr x9, MinimalSecVectors
  msr vbar_el1, x9
  isb
  bl MinimalSecMain
.Lhalt:
  b .Lhalt
.Lbad:
  mov x0, #1
  ret
.size _ModuleEntryPoint, . - _ModuleEntryPoint
.balign 2048
.global MinimalSecVectors
MinimalSecVectors:
.rept 16
  b .Lhalt
  .balign 128
.endr
