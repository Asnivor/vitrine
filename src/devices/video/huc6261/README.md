<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# HuC6261

Hudson's colour encoder of the PC-FX. It counts the television's lines (262 or 263, or two fields in turn), holds 512 colours of 8 bits of
Y and 4 each of U and V, and puts seven layers over each other by priorities: tiles and sprites of the two HuC6270s, the HuC6272's four, the
HuC6271's packed picture. Three pairs of factors mix a layer with what is behind it (the "cellophane"), and a range of colours can take the
packed picture's dots away (the chroma key).

Ported from MAME @ db241df3f0 `src/devices/video/huc6261.cpp` (Wilbert Pol, BSD-3-Clause).

The machine calls `begin_line()` at each line's sync and `draw()` with what the other chips have for it. A dot of the HuC6270s takes 4 clocks or 3.
A line is drawn in one piece, so a register that changes within it counts from the point up to which `draw()` was called.

Not modelled: the television's own filtering. Tests: `[huc6261]`.
