// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <AsmMacroLib.h>

// x0 = the marker's address, x1 = its copy's. DarwinBoot's DarwinEnter sequence
// (clean to PoC, invalidate the I-cache, clear SCTLR_EL1 M, C and I, flush the
// TLB), then "!S9MMUOF" at both addresses with the MMU off, then PSCI
// SYSTEM_RESET. Never returns. UEFI maps RAM one to one, so the code keeps
// running at the same addresses with the MMU off.
ASM_FUNC(MmuOffMark)
  msr daifset, #15
  // Clean and invalidate both marker lines to PoC
  dc civac, x0
  dc civac, x1
  dsb sy
  ic iallu
  dsb sy
  isb
  mrs x4, sctlr_el1
  bic x4, x4, #1
  bic x4, x4, #4
  bic x4, x4, #0x1000
  msr sctlr_el1, x4
  isb
  tlbi vmalle1
  dsb sy
  isb
  // "!S9MMUOF", little-endian
  movz x5, #0x5321
  movk x5, #0x4D39, lsl #16
  movk x5, #0x554D, lsl #32
  movk x5, #0x464F, lsl #48
  str x5, [x0]
  str x5, [x1]
  dsb sy
  // PSCI SYSTEM_RESET
  movz w0, #0x0009
  movk w0, #0x8400, lsl #16
  smc #0
1:
  wfi
  b 1b
