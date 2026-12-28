<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SPC700

Sony's processor in the Super Nintendo's sound unit: a relative of the 6502 with a direct page, bit instructions, and 16-bit sums in Y and A.

- **Where it comes from**: ported from ares (`ares/component/processor/spc700`, ISC), and rewritten so that it stops between any two cycles on the bus.
  Each opcode is a list of steps in a table; `cycle()` tells the machine what is on the bus next, `complete()` ends it.
- SLEEP and STOP wait until a reset, as nothing interrupts it in this unit.
- `disassemble_spc700()` lists an instruction with Sony's names.

Tests: `[spc700]` runs the SingleStepTests set (MIT, github.com/SingleStepTests/spc700), which has every cycle's address and data. Two cases of each
opcode are committed in `tests/data/spc700`; the 256,000 of the whole set are local, in `tests/data/local/spc700/v1`.
