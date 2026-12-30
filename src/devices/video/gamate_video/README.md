<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Gamate video

The video part of the chip in Bit Corporation's Gamate: 160 by 150 dots in four tones from two planes of 8K, with
scrolling and two ways of keeping lines at the top still. The machine calls `draw_line()` for each line when the chip sends
it, so a register changed in the middle of a picture shows below.

Our own code, written from Kevin Horton's measurements ("Gamate Inside", V1.00, 2016). The four colours are those of MAME's
`gamate_v.cpp` (David Haywood).

Not there: the glass's slowness.

Tests: `tests/` (`[gamate_video]`).
