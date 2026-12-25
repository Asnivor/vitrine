<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Microelectronic-Marin E050-16 real-time clock

The clock and calendar chip of the Luxor ABC 806: three wires (chip select, clock, data), BCD registers and a 32,768 Hz
crystal.

The protocol is ported from MAME `src/devices/machine/e0516.cpp` by Curt Coder (BSD-3-Clause), and checked against the
clock routine in the ABC 806's CP/M 3.

- Four bits choose a register (hour, minute, day, month, year, day of the week, second, or all of them) and the
  direction, on the clock's rising edges; the data follow, eight bits a register, the lowest first. A read's bits come
  out on the falling edges.
- The machine gives the processor's clock to `run_to()`, which counts the seconds.
- The host's clock is never read: `start("YYYY-MM-DD HH:MM:SS")` sets the date.

Not modelled: the RESET pin and the outputs once a second, minute, hour and day, which the ABC 806 leaves alone; and the
OUTSEL pin, which it ties high.

An assumption: a write takes the lowest bit first, as a read gives it. MAME takes the highest first, which would not read
back as it was written. No program that sets the clock was found to settle it.

Tests: `tests/e0516_tests.cpp`.
