<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MM58274

National Semiconductor's MM58274C: a real-time clock of sixteen registers of four bits, in the Myarc Geneve 9640. It
came after the MM58174A (`../mm58174/`), with the registers in another order, a year of two digits and an interrupt.

- Origin: Vitrine's own, from National's data sheet.
- **0** is the control register. Written, it stops the clock or the interrupt and says what register 15 is; read, it
  gives two flags (the time has changed since the last look, and the interrupt), and clears them.
- **1 to 14** are the time in decimal digits: tenths of a second (which can only be read), seconds, minutes, hours, day,
  month, year and weekday (1 to 7).
- **15** is the clock's setting (12 or 24 hours, afternoon, years since the last leap year) or the interrupt's period
  (0.1, 0.5, 1, 5, 10, 30 or 60 seconds, once or again and again).
- The time is the machine's, from a moment that the machine sets, so a recording reads the same clock on every run.
- The test mode isn't there.
- Tests: `tests/mm58274_tests.cpp` (`[mm58274]`).
