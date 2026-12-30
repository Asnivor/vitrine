<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Watara Supervision screen

The Supervision's 160 by 160 liquid crystal panel in four greys, and the part of its chip that scans it from 8K of video
RAM. The scan runs on its own clock; the machine calls `tick()` for every clock and `render()` when it wants the picture.

Our own code, written from Kevin Horton's measurements ("Supervision Reverse Engineering Notes", V4.00, 2011). The four greys
are those of MAME's `svision.cpp` (Peter Trauner).

Not there: the two fields of one bit a dot that make the greys, and the glass's slowness.

Tests: `tests/` (`[svision_lcd]`).
