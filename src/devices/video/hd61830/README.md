<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hitachi HD61830

The LCD controller of the Tandy 200's 240x128 display (`src/cores/m100`), with 8K of display memory.

- `hd61830.h`, `hd61830.cpp`: ported from MAME `src/devices/video/hd61830.cpp` (BSD-3-Clause, Curt Coder;
  `licenses/MAME-kyocera-BSD-3-Clause.txt`). Vitrine's gives the dots to the machine to draw.
- Not modelled: the character mode (its generator is a ROM on the chip, not dumped) and the busy flag.
- Tests: `tests/hd61830_tests.cpp`, tag `[hd61830]`.
