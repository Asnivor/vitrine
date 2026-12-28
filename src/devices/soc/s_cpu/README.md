<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Super Nintendo S-CPU

The Ricoh 5A22, the Super Nintendo's processor chip: a 65C816 (`devices/cpu/w65816`) with the parts that Nintendo added to it.

## Where it comes from

ares' `ares/sfc/cpu` (ISC), commit 620acad1fa. Rewritten as a template over the console's bus.

## The model

- **Time** is in clocks of the crystal, two at a time. An access takes 6, 8 or 12, by its address and by the speed that register 420Dh sets.
- **DMA**: eight channels, which wait for the chip's own clock of eight before and after. A channel for each line (HDMA) comes before a plain copy.
- **Product and quotient** are worked out a bit in each cycle, so a program that reads too early gets a part of them.
- **Interrupts**: at the picture's end, and by the beam's column, line or both.
- **Refresh**: the memory is away for 40 clocks in each line.
- **Controllers** are read by the chip in the lines after the picture, sixteen bits each from four lines.

It is the chip's second version. The first one's fault, where a copy that ends as a line's copy begins stops the console, is left out.

Tests: `[s_cpu]`, and the console's own test cartridge (`tests/roms/snes`).
