<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Capcom CPS-A and CPS-B

`Cps1Video`: the picture of Capcom's CPS-1 boards, which the CPS Changer (`cpschanger`) is. 384 by 224 dots at 59.64 Hz:
three layers of tiles (8, 16 and 32 dots square, 64 by 64 of each), 256 sprites that can each be a block of 16 by 16
tiles, and 3072 colours of 16 bits, four of which are a brightness.

- The game gives `Registers`, which of the CPS-B's 32 registers does what, and `Map`, the PAL on its board that says which
  tiles are for which layer. A tile that the PAL doesn't know isn't drawn.
- `begin_line()` draws a line with the registers as they are at its start, takes the sprites over at line 240 for the
  next picture, and says how long the DMA keeps the 68000 off its bus.
- The palette is copied when its address is written, in the pages that the CPS-B lets through.

From MAME (BSD-3-Clause, Paul Leaman): the registers, the maps' form, the layout of the tables, the rule about what hides
sprites. From jtcores (GPL-3.0-or-later, Jose Tejada and Andrea Bogazzi), who took the chips apart: the DMA's times and
the measured table of colours (`pal_lut.hex`), which is darker in the middle than MAME's formula.

Open: the two star fields (Forgotten Worlds and Strider, which never came out for the CPS Changer); how many sprites fit
in a line.
