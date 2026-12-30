<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SNK LSPC

The picture of the Neo Geo (1990): the LSPC2-A2 that lists and shrinks the sprites, the line buffers in the NEO-B1, and the colours' resistors.
There is no background: everything is made of 380 columns of 16 dots by up to 512, and one layer of 40 by 32 fixed characters is over them.

## Where it comes from

MAME's `neogeo_spr` and `neogeo_v` (BSD-3-Clause) for the memory, the sprites and the colours, Geolith's `geo_lspc.c` (BSD-3-Clause) for the
points of a line, and the Neo Geo Development Wiki's measurements. All rewritten.

## The model

- **Time** is in the 68000's cycles, two for a dot: 768 a line, 264 lines. `run()` stops at the points where something happens: the blank's
  interrupt, a line's first dot, its sprites (two lines ahead, as there are two buffers), its end, and the count that a program reads.
- **Sprites**: 96 on a line in the order of their numbers. The chip's own lists are written to its memory as on the console. Columns join the
  one before. Height comes from a table that the console has in a ROM, `000-lo.lo`; it follows a rule (`make_heights`), so the file isn't needed.
- **Characters** beyond the first 4096 are chosen as the cartridge's board does it, by rows or by a second map.
- **Colours** are looked up as each dot goes out, so a change in the middle of a line shows there. Their levels are the resistors'.
- **The timer** counts dots, and can begin again when it is written, at the blank and at its end.

## Left out

- The dots of a wrong colour that a write to the colours makes while the picture is drawn.
- The arcade board's 50 Hz picture with 312 lines.

Tests: `[snk_lspc]`, and the console's own test cartridge (`tests/roms/neogeo`).
