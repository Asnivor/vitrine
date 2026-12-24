<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MC6840

Motorola's programmable timer. The Polycorp Poly keeps the time of day and beeps with one; its server, the Proteus,
clocks the network with another. The Fujitsu FM-11 beeps with one, on a clock of 19,200 Hz from outside.

- Origin: Vitrine's own, from Motorola's data sheet.
- The two measuring modes, of frequency and of pulse width, aren't there: the timers run on in them.
- Tests: `tests/mc6840_tests.cpp` (`[mc6840]`).
