<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MSM5832

Oki's MSM5832: a battery-backed clock of thirteen 4-bit registers, driven by a parallel port. The Lobo MAX-80 has one on its
Z80 PIO.

**Written from:** Oki's MSM5832RS data sheet, and the MAX-80's technical reference for how one is wired. Vitrine's own code.

## The model

- **Registers 0-12**: seconds, minutes, hours (units then tens of each), the weekday, day, month, year. H10's bit 3 is the
  24-hour mode and bit 2 PM; D10's bit 2 reads 1 in a leap year.
- **HOLD** keeps the second's carry back until it goes. **READ** puts the addressed digit on the data bus, which is otherwise
  high. A digit is stored as **WRITE** goes low.
- The calendar is the shared [`Msm6242`](../msm6242/README.md)'s, whose registers are the same in another order.
- Not modelled: the address's set-up times, the +/-30 second pin and register 15's reference signals.
- **Time** is the machine's, from `advance()`, starting at the moment `start()` is given.

## Tests

`tests/msm5832_tests.cpp`, tag `[msm5832]`: reading and setting through the lines, HOLD, the 12-hour mode, a state.
