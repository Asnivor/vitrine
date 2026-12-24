<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MM58174

National Semiconductor's MM58174A: a real-time clock of sixteen registers of four bits, in the Olivetti M24 (AT&T 6300)
at ports 70h to 7Fh.

**Ported from:** MAME's `src/devices/machine/mm58174.cpp` (BSD-3-Clause, Raphael Nabet and Sergey Svishchev): the
registers and what they do. The counting is Vitrine's own.

## The model

- **Registers 1 to 12** are the time in decimal digits: tenths of a second, seconds, minutes, hours, day, weekday
  (1 to 7) and month. The seconds can only be read.
- **13** says how long ago the last leap year was, a bit for each year. The chip keeps no year.
- **14** starts and stops the clock. Stopping it clears the seconds.
- **15** reads back what was written. Its interrupt isn't modelled: the M24 has it connected to nothing that is known.
- The time is the machine's, from a moment that the machine sets, so a recording reads the same clock on every run.

## Tests

`tests/mm58174_tests.cpp`: a leap day, stopping and starting, and the digits being set.
