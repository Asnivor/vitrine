<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SNK K1GE and K2GE

`K1ge` is the video chip of the Neo Geo Pocket, with eight greys, and with `K1geKind::K2ge` the Color's, with 146 of
4096 colours, which can also colour the older chip's greys in. It has two planes of 32 by 32 characters, 64 sprites that
can hang on one another, and a frame round a window, on 160 by 152 dots.

It is a rewrite of ares @ 620acad1fa `ares/ngp/kge` (ISC, Near).

- A line is 515 clocks of 6.144 MHz: three for a dot, and 35 between two lines. A picture has 199 lines.
- Both pins are low for what they announce. The console's program takes the picture's end at the falling edge.
- A line is drawn up to the present dot before a program changes anything. Its sprites are looked up at its start.

## Open

- The chip can't always look up all its sprites in time, and says so in bit 7 of 8010h. Ours always can.
- What a write to the reset register does beyond the interrupts and the number of lines isn't known.
- The window's registers are said to count from the next picture on; ours count at once, as ares has it.
