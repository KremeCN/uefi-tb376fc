/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* General-registers-only AArch64 SMCCC / PSCI 1.0 SMC helper (no FP/SIMD). */

.text
.balign 4

.global Tb376fcPsciSmc
.type Tb376fcPsciSmc, %function
Tb376fcPsciSmc:
  smc #0
  ret
.size Tb376fcPsciSmc, . - Tb376fcPsciSmc

.section .note.GNU-stack,"",%progbits
