<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NEC uPD7227

The controller and driver of dot-matrix LCDs, six of which make the Epson HX-20's 120x32 display (`src/cores/hx20`).

- `upd7227.h`, `upd7227.cpp`: ported from MAME `src/devices/video/upd7227.cpp` (BSD-3-Clause, Curt Coder;
  `licenses/MAME-hx20-BSD-3-Clause.txt`). Vitrine's takes whole clock pulses, and gives the dots to the machine to draw.
- Not modelled: the time a command takes, the multiplexing and frame rate commands, and the blinking memory.
- Tests: `tests/upd7227_tests.cpp`, tag `[upd7227]`.
