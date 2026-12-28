<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Motorola MCD212

The video decoder and system controller of the CD-i players. It has two planes, each out of 512K that it shares with
the processor. Ported from MAME (`src/mame/philips/mcd212.cpp`, BSD-3-Clause, @ db241df3f0).

- **Planes**: DYUV (the photographs), colour tables of 256, 128 or 16 colours, runs of equal dots, dots held for 2 to 16,
  and 15 bits over both planes. A line has 384 dots, or 768 of 16 colours.
- **Lists in memory**: the ICA before each picture, the DCA with 64 bytes after each line. They set every register, so a
  picture can change from line to line.
- **Laying over**: transparent by a colour, by a bit of each dot, or by two mattes whose edges the registers have; both
  planes can be mixed with weights that change along the line. Behind them is a colour, or the outside picture of an
  MPEG cartridge (`set_outside_line`).
- **A cursor** of 16 by 16 dots, which can blink. Its times are in fifths of a second at 50 and at 60 pictures.
- **Picture**: 768 dots by 280 or 240 lines, given out with each line twice, or with the two fields woven. In the
  interlaced picture the other field is part of the savestate.
- **Waiting**: `ram_wait()` and `rom_wait()` tell how long the processor waits for the memories.
- The lists are read at one moment, not word by word, and a line is drawn at its beginning.

Unlike MAME, the matte registers begin each line with the weights that were set, also after a matte at dot 0 has
changed them, and a change of the number of mattes counts at once.

Tests: `[mcd212]`.
