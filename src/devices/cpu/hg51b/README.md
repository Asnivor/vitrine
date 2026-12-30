<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Hitachi HG51B S169

A signal processor of 24 bits, sold as Capcom's Cx4 in Mega Man X2 and Mega Man X3 (Super Nintendo).

## Where it comes from

ares' `ares/component/processor/hg51b` and `ares/sfc/coprocessor/hitachidsp` (ISC), commit 620acad1fa. Rewritten.

## The model

- One instruction in a cycle, three for a jump that is taken. Accesses to the cartridge's memories go on beside the program.
- Two pages of 256 instructions, fetched from the ROM one instruction at a time. While the chip fetches for the console or copies, the console gets
  only the vectors that are in the chip.
- `load()` takes the table of 1024 words, 3072 bytes with the lowest of each word first.
- The overflow flag of a subtraction is as ares has it.
- Left out: the second way of laying out the memories, and the select line for a second ROM, which no cartridge needs.

Tests: `[hg51b]`.
