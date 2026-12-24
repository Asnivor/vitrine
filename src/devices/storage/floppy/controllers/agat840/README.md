<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Agat 840K disk controller

The Soviet controller 3.089.023 for two 5.25-inch drives of 80 tracks and two sides. It holds two 8255s, a shifter and an
MFM coder, and leaves the rest to the 6502. A byte passes the head every 32 µs. One recorded with a clock pulse missing
sets a flip-flop, and a program finds each field by it.

| Port | Read | Write |
|---|---|---|
| 0 | port A of the first 8255, which goes nowhere | the same |
| 1 | the selected drive: its kind, index, write protection, track 0, ready | |
| 2, 3 | port C of the first 8255 | direction, drive, side, writing and motor; 3 sets or clears one bit |
| 4 | the byte read | |
| 5 | | the byte to write |
| 6 | bit 7 ready, bit 6 clear once a sync byte has passed | |
| 7 | | which of reading and writing the ready bit follows |
| 8 | | the byte being written is a sync byte |
| 9 | | a step |
| 10 | | arms the sync flip-flop |

The motor turns for a second after it is switched off. Write precompensation has no effect on a byte-level disk, so its two
bits are only kept.

`Agat840` runs on the CPU's clock through `tick()`, with no virtual calls. Its disks are `formats/agat`'s. The behaviour is
that of the controller's technical description and programmer's manual (agatcomp.ru). MAME's `agat_fdc.cpp` (BSD-3-Clause)
was read alongside; no code was taken. Tests: `[agat840]`.
