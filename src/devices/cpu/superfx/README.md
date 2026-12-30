<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Super FX

Argonaut's processor in some of the Super Nintendo's cartridges: the MARIO chip of Star Fox, the GSU-1 and the GSU-2.

## Where it comes from

ares' `ares/component/processor/gsu` and `ares/sfc/coprocessor/superfx` (ISC), commit 620acad1fa. Rewritten.

## The model

- **Time** is in clocks of 21.4 MHz, by instruction. An access to a memory takes 5 or 6, one to the cache 1 or 2.
- **The cache** fills a row of sixteen bytes at a time, and the console can write it.
- **The buffers**: the byte at R14 arrives, and a byte for the RAM is stored, while the program goes on. An instruction that needs the same buffer waits.
- **Whose memory it is**: the console can take the ROM and the RAM away. An instruction that needs one then doesn't begin.
- **Dots** are gathered in two rows of eight before they go to the RAM, and a row that isn't full costs a reading first.

Tests: `[superfx]`.
