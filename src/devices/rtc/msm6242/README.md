<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MSM6242

Oki's MSM6242: a real-time clock of sixteen 4-bit registers. The SAM Coupé's SAMBUS expansion carries one, read
through port &EF with the register in the port's top four bits; MasterDOS dates its files by it.

**Written from:** Oki's MSM6242B datasheet (the register map, HOLD, the 30-second adjust, REST, STOP, the 12- and
24-hour modes). Vitrine's own code. SimCoupe's `Base/Clock.cpp` (GPL-2.0-or-later) was read for how the SAM wires
it.

## The model

- **Registers 0-C** are the time in BCD digits: seconds, minutes, hours, day, month, year (two digits), and the
  weekday (0-6, whatever the software counts from). A write sets one digit.
- **CD:** HOLD (bit 0) keeps the second's carry back until it is cleared, and then counts it; the IRQ flag
  (bit 2) is kept; the 30-second adjust (bit 3) rounds to the nearest minute. BUSY (bit 1) reads 0: the carry
  is instant.
- **CE** is kept as written (the interrupt output isn't wired on the SAM).
- **CF:** REST (bit 0) holds the clock and starts the second again; STOP (bit 1) holds it; bit 2 is 24-hour
  mode (the start), which changes only with REST set. In 12-hour mode H10's bit 2 is PM.
- **The calendar:** the months' lengths, a leap year every four (the two-digit year).
- **Time:** the machine's, from `advance()`, from a fixed moment the machine sets, so a recording reads the same
  clock on every run. The state holds it all, the part-second too.

## Tests

`tests/msm6242_tests.cpp`: the carries (a minute, a leap day, a year), HOLD, setting the digits, 12-hour PM, REST
and STOP, and a state.
