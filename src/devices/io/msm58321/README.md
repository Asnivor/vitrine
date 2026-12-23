<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# OKI MSM58321 real-time clock

The clock and calendar chip of the Fujitsu FM Towns.

The register model is ported from MAME `src/devices/machine/msm58321.cpp` and `.h` by Curt Coder and Sven Schnelle
(BSD-3-Clause). MAME's timers and pin callbacks are replaced: the machine counts the 32,768 Hz crystal for `run_to()`, and
calls `write_address()`, `write()` and `read()` when it works the strobes.

- BCD seconds to tens of years, the day of the week from 0 (Sunday), 12- and 24-hour counting, and the leap year's choice
  in the tens of days (OKI's data sheet).
- BUSY, for the 244 us before each second and 427 us after it.
- Register 13 clears the divider; 14 and 15 give the reference signals.
- The host's clock is never read: `start("YYYY-MM-DD HH:MM:SS")` sets the date.

Not modelled: the STOP and TEST pins.

Tests: `tests/msm58321_tests.cpp`.
