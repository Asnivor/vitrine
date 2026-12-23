<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hitachi HD44102

The column driver of dot-matrix LCDs, ten of which make the TRS-80 Model 100's 240x64 display (`src/cores/m100`).

- `hd44102.h`, `hd44102.cpp`: ported from MAME `src/devices/video/hd44102.cpp` (BSD-3-Clause, Curt Coder;
  `licenses/MAME-kyocera-BSD-3-Clause.txt`). Vitrine's gives the dots to the machine to draw.
- Not modelled: the busy flag and the chip-select pins, which the machine sees to.
- Tests: `tests/hd44102_tests.cpp`, tag `[hd44102]`.
