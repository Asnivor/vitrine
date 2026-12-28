<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Epson SED1520

The controller and driver of dot-matrix LCDs of 61 or 80 columns, two of which make the display of Hartung's Game Master (`src/cores/gamemaster`).

- `sed1520.h`, `sed1520.cpp`: ported from MAME's `src/devices/video/sed1520.cpp` (BSD-3-Clause, Sandro Ronco;
  `licenses/MAME-consoles-BSD-3-Clause.txt`).
- Different from MAME: the first line shown is heeded, the status has its two bits as in Epson's data sheet, and static drive shows every dot.
- Not modelled: the time a command takes and the duty.
- Tests: `tests/sed1520_tests.cpp`, tag `[sed1520]`.
