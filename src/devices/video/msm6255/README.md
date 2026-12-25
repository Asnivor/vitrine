<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MSM6255

OKI's LCD controller for dot-matrix panels, which drives the upper and lower halves of one at the same time: its
registers, its graphics and its text, and the text's cursor. The Bondwell 2 (`src/cores/bondwell/`) has one, in
graphics.

Ported from MAME's `src/devices/video/msm6255.cpp` (BSD-3-Clause, Curt Coder; `licenses/MAME-bondwell-BSD-3-Clause.txt`).
In text MAME moves on by a row of characters at every line; here all the lines of a row share it, as the raster address
needs. No machine of ours uses text, so that is untried.

Not done: the time a frame takes, which follows from the registers and the clock, and the data lines' width (four bits,
two or one), neither of which a program sees.

Tests: `[msm6255]` in `tests/`.
