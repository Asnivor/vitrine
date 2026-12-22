<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NEC V20 and V30 (uPD70108, uPD70116)

`V30<Link>` and `V20<Link>` are one class template, `NecV30<Link, kWordBus>`, with the 8086's `Link` (`cpu/i8086`): either
goes where an 8088 or 8086 does. They are accurate to the clock.

- `v30.h`: the class and its state.
- `v30_bus.inl`: the bus interface unit, interrupts, HALT, the boundary between instructions, savestates.
- `v30_execute.inl`: the decoder, the ALU and the instructions shared with the 80186.
- `v30_extended.inl`: NEC's own, after 0Fh.
- `v30_8080.inl`: 8080 mode (BRKEM to RETEM, CALLN).

The folder isn't part of `cpu/i8086`, because the chips have only the instruction set and the pins in common: the bus unit,
the effective address adder, the microcode and the undefined flags are all different.

## Where it comes from

**XTCE-Blue** (`github.com/dbalsom/XTCE-Blue`, commit 8b6cb28, MIT, Daniel Balsom), file
`src/core/generated_VX0/GeneratedCpu.h`: the bus unit's rules, the decoder's timing and the ALU. XTCE-Blue interprets NEC's
microcode; here the routines are written out in C++, one `word()` a microcode step, and no microcode image is in the
repository. The licence is in `licenses/XTCE-Blue-MIT.txt`.

## Behaviour worth knowing

- MD, PSW's bit 15, is 0 in 8080 mode (`native_mode()`). POPF and RETI can only change it between BRKEM and RETEM.
- 8080 mode uses AL, CX, DX, BX and BP for A, BC, DE, HL and SP. SP stays the native stack, for interrupts.
- AC in 8080 mode is the 8086's, not the 8080's, after subtractions, ANA and DAA.
- AAD multiplies by ten whatever its operand is; AAM uses its operand.
- 63h, D6h and the undefined opcodes of 8080 mode have no routine: the microcode runs on through empty words into the next
  one, which is what happens here too. Undefined opcodes after 0Fh do nothing here; what the chip does isn't known.
- FPO2 (66h, 67h) reads its operand and does nothing: no machine here has NEC's own coprocessor.

## Tests

- `tests/v30_sst_tests.cpp`: SingleStepTests' V20 v1 (3,125,000 tests, native mode, no wait states or interrupts). **All
  pass**, clock by clock. The V30 runs the same tests with registers, flags and memory compared: all pass. There is no
  recording of a V30, so its clocks rest on the V20's rules with a word bus.
- `tests/v30_tests.cpp`: reset, HOLD, interrupts, 8080 mode (every documented opcode from random states against `cpu/i8080`),
  savestates in both modes.
- `cpu/x86/tests/pc_post_tests.cpp`: the IBM XT's BIOS passes its power-on test and boots a disk with a V20.
