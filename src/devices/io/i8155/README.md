<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 8155

The 8155's (and 81C55's) three ports and 14-bit timer, for the TRS-80 Model 100 and its relatives (`src/cores/m100`).

- `i8155.h`, `i8155.cpp`: follow MAME's `src/devices/machine/i8155.cpp` (BSD-3-Clause, Curt Coder and AJR;
  `licenses/MAME-kyocera-BSD-3-Clause.txt`). Vitrine's works the timer out from the clock when it is looked at, in place
  of MAME's timers.
- Left out: the 256 bytes of RAM, which those machines don't connect, and the ports' strobed modes.
- Tests: `tests/i8155_tests.cpp`, tag `[i8155]`.
