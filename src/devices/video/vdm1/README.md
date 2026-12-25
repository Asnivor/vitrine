<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# VDM-1

Processor Technology's Video Display Module of 1975, a card for the Altair bus, and the same circuit in the Sol-20: 16 lines of
64 characters from 1K of memory, in cells of 9 dots by 13 lines, with a Motorola MCM6574 or MCM6575 as its character
generator. A character with its high bit set is shown in reverse, steady or blinking: programs draw their cursor so.

- The **scroll port**'s low half says which line of memory is at the top. Its high half darkens that many lines from the top.
- **Switches**: the cursor's kind, whether control characters show, and black on white.
- Codes with tails (`, ; g j p q y`) sit three lines lower.

The machine draws the picture line by line with `draw_line()` and calls `frame()` once a frame.

Written for Vitrine; the cell, the lowered characters and the switches are as in MAME's Sol-20 driver
(`src/mame/skeleton/ptcsol.cpp`, BSD-3-Clause, Robbbert), read as documentation. Not modelled: the blinking's exact rate, which
a capacitor sets, and the display going dark for the moment the CPU reads or writes its memory.

Tests: `tests/vdm1_tests.cpp` (`[vdm1]`).
