<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Epson Model 160

The small dot-matrix printer mechanism built into the Epson HX-20 (`src/cores/hx20`): 144 dots across, printed by four
solenoids over 36 dots each.

- `epson_m160.h`, `epson_m160.cpp`: ported from MAME `src/devices/machine/epson_m160.cpp` (BSD-3-Clause, Curt Coder;
  `licenses/MAME-hx20-BSD-3-Clause.txt`). Vitrine's counts the machine's cycles, and gives the rows of dots to the host's
  printer window instead of drawing a page.
- Not modelled: the motor's run-up and run-down, and what a solenoid held down draws.
- Tests: `tests/epson_m160_tests.cpp`, tag `[epson_m160]`.
