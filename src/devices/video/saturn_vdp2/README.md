<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Saturn's VDP2

Four scrolled planes and two turned ones from 512K of memory, in cells or as bitmaps, over each other and over the VDP1's picture: priorities,
transparency, colour offsets, shadows, windows, line scrolling, zooming, mosaic and 4K of colours. It also makes the picture's timing, of 320 to 704
dots and 224 to 256 lines, interlaced or not, and tells the VDP1 and the console of it.

`SaturnVdp2` has the beam, the registers and the memory; `SaturnVdp2Picture` draws, from what it is told in orders. With `draw_aside` a thread of its
own does so (`common/ordered_worker.h`), to the same picture: a test with random programs compares both, dot for dot.

Ported from Ymir @ d82da4045e `hw/vdp` (GPL-3.0-only). The picture is drawn a line at a time, so a register that changes within a line counts from the
next one. `[saturn_vdp2]` tests it.
