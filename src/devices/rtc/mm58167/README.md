<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MM58167A

`Mm58167` is National Semiconductor's real-time clock, which the Kaypro 2X and the Kaypro 10 of 1984 have on their
boards. It counts from thousandths of a second to months, in BCD, but has no year: software asks for it.

- The time, the eight bytes of RAM that it is compared with, the interrupts of each counter and of the comparison, the
  resets, and the bit that says the time changed during a read.
- It runs on the machine's own time from a moment that the core sets, so that a recording always reads the same clock.
- The standby interrupt and the test mode are not there.

Written for Vitrine from National Semiconductor's data sheet; nothing is ported. The tests are in `tests/`.
