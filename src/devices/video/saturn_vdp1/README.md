<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Saturn's VDP1

It draws from a list of commands in its 512K: sprites, sprites made larger or bent into any four-sided shape, polygons and lines, with shading,
half brightness and transparency, into one of two frame buffers of 256K. The VDP2 shows the other one. `run()` draws for so many clocks, dot by dot,
so that a list that is too long for its frame is cut off as it is on the console. `draw_aside()` has another thread draw the dots, by a second
`SaturnVdp1` that is told of every write and command. This one then works out the time alone.

Ported from Ymir @ d82da4045e `hw/vdp` (GPL-3.0-only), whose steppers for lines were made after tests on a console. Ymir also has corrections for
single games; those aren't here.

How long the drawing takes is Mednafen's (beetle-saturn-libretro @ 863e8760cc, GPL-2.0-or-later): 16 clocks for a command, 12 for each line of
a shape, one for a dot, six where what lies under it is read first, and about a fifth on top. `[saturn_vdp1]` tests it.
