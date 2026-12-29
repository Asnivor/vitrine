<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MK48T08

Mostek's "Timekeeper", later SGS-Thomson's: 8K of static RAM with a battery on top of the chip, whose last eight bytes
are a clock and calendar. In the CD-i players it keeps the settings and the games' scores.

- Origin: Vitrine's own, from the data sheet.
- **1FF8h** is the control register. While its bit 7 or bit 6 is set the registers stand still; when bit 7 falls, what
  was written becomes the time. **1FF9h to 1FFFh**: seconds (bit 7 stops the clock), minutes, hours, weekday, day, month
  and year, in decimal digits.
- The time is the machine's, from a moment that the machine sets. The calibration and the test bits do nothing.
- Tests: `tests/mk48t08_tests.cpp` (`[mk48t08]`).
