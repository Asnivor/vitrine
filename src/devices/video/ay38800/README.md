<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# General Instrument AY-3-8800-1 (GIC)

The Graphics Interface Chip of the Unisonic Champion 2711: a picture for card games, a tone, and the processor's clock.
It has no registers. It reads 256 bytes of RAM that it shares with the processor, which has them for 68 of the 262 lines.

| Bytes | |
|---|---|
| 00h-47h | 12 lines of 6 characters on the left |
| 48h-95h | the table: 6 lines of 13 places, twice as high |
| 96h | the tone: 1, 2 or 4 for about 2000, 1000 and 500 Hz, 0 for silence |

On the table the byte's upper two bits say what is there: 0 is a character in the lower half, 1 a card (bits 0-3 the
value, bits 4-5 the suit, with bit 4 for red), 3 a white block. 2 isn't known, and shows the green cloth here.

The tone's counter starts again with each field, so it buzzes. That, the clocks and the layout are what David Viens
measured for MAME's `src/mame/unisonic/gic.cpp` (BSD-3-Clause), which this is derived from. The colours are MAME's.

The character set is in the chip and hasn't been read from one: the known file is a drawing of it. The machine passes it
in.

Tests: `tests/ay38800_tests.cpp` (`[ay38800]`).
