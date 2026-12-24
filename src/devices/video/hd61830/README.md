<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hitachi HD61830

The LCD controller of the Tandy 200's 240x128 display (`src/cores/m100`) and the Husky Hunters' (`src/cores/husky`), with
8K of display memory.

- `hd61830.h`, `hd61830.cpp`: ported from MAME `src/devices/video/hd61830.cpp` (BSD-3-Clause, Curt Coder;
  `licenses/MAME-kyocera-BSD-3-Clause.txt`). Vitrine's gives the dots to the machine to draw.
- Its character generator is a ROM on the chip that nobody has dumped, so a machine that uses the character mode gives the
  dots of the 96 ordinary characters with `set_font()`; the others are blank.
- Not modelled: an outside character generator, and the busy flag.
- Tests: `tests/hd61830_tests.cpp`, tag `[hd61830]`.
