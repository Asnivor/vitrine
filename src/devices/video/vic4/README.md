<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# VIC-IV

The MEGA65's video chip: the VIC-II's and VIC-III's registers and its own at $D048-$D07F. `vic4.cpp` draws a physical
raster at a time, 800 dots wide, from the registers as they are when the machine says the raster has ended.

**Origin**: the MEGA65 Book's appendix "VIC-IV Video Interface Controller" (GNU FDL 1.3 or later) for the registers,
and Xemu's `targets/mega65/vic4.c` and `vic4_palette.c` (GPL-2.0-or-later, LGB and Hernán Di Pietro), from which come
the way a raster of text is put together, the positions that the "hot" registers work out, and the table of the
registers as a started machine has them. The files keep Xemu's notice.

What it does:

- the personalities chosen by the key at $D02F, each with its own registers;
- the hot registers: $D011, $D016, $D018, $D031 and the video bank set the borders, the text's place, the screen's,
  the characters' and the sprites' pointers;
- text in 40 and 80 columns and any CHRCOUNT, with the VIC-II's multicolour and extended colour, the VIC-III's
  attributes, 16-bit characters with their flips, trims and GOTOX, full colour and nibble colour characters;
- the VIC-II's bitmaps, and the VIC-III's bitplanes;
- sprites: the VIC-II's, 64 dots wide, of any height, of sixteen colours, tiled, at 640 dots, with both collisions;
- four palettes of 256, with the C65's sixteen fixed colours;
- the raster interrupt, by the VIC-II's raster or by the physical one.

Not there yet: alpha blending, the raster rewrite buffer's double height,
V400 with CHRYSCL, the display address translator, the debug registers. PALNTSC ($D06F) can't be changed by a program.

Tests: `tests/vic4_tests.cpp`. Used by [the MEGA65](../../../../docs/mega65.md).
