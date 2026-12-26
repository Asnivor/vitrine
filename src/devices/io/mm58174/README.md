<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MM58174A real-time clock

National Semiconductor's clock and calendar chip of the Corvus Concept (`cores/concept`): sixteen 4-bit registers.

- `mm58174.h`, `mm58174.cpp`: `Mm58174`. Written for Vitrine from the data sheet; nothing is ported.
- Time is the machine's clock: `start("YYYY-MM-DD HH:MM:SS")` sets the date, `run_to()` counts tenths of a second
  from it. The chip knows the year only as the count of years since a leap year.
- The digits can be written, the start/stop register stops and starts the count (starting clears the seconds).
- Not modelled: the interrupt (its register reads 0), the test register, and the rule that a read during a change
  returns 15.
- Tests: `tests/mm58174_tests.cpp`, tag `[mm58174]`.
