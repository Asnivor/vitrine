<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PlayStation GPU

Original software implementation from psx-spx Graphics Processing Unit.
GP0 accepts FIFO words and GP1 controls the display. The board supplies GPU
clocks and scan position. Draw operations change 1024 by 512 VRAM directly,
then hold the command processor busy for an estimated number of clocks.

The [psx][gpu] tests cover packet boundaries, transfers, blending, shared
edges, texture windows and packed display data. The board's [psxvram] tests
compare eleven console captures, including CLUT reuse. See docs/psx.md for
the two differences in lines and transparency. The early revision selector
currently affects register queries and rectangle flips. Revision-specific
dithering, exact timing and interrupted drawing need further work.
