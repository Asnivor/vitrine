<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Saturn's VDP1

It draws from a list of commands in its 512K: sprites, sprites made larger or bent into any four-sided shape, polygons and lines, with shading,
half brightness and transparency, into one of two frame buffers of 256K. The VDP2 shows the other one. `run()` draws for so many clocks, dot by dot,
so that a list that is too long for its frame is cut off as it is on the console.

Ported from Ymir @ d82da4045e `hw/vdp` (GPL-3.0-only), whose steppers for lines were made after tests on a console. Ymir also has corrections for
single games; those aren't here.

The time is a guess: one clock a dot and sixteen for each command. `[saturn_vdp1]` tests it.
