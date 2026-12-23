<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MM58167 real-time clock

National Semiconductor's MM58167: counters in BCD from thousandths of a second to months, eight bytes of memory that are
compared with them, and interrupts each tenth of a second, second, minute, hour, day, week and month, or when the memory
equals the counters. It has no year and knows no leap years. The Apple III has one.

## Origin

MAME's `src/devices/machine/mm58167.cpp` and `.h` by R. Belmont (BSD-3-Clause), rewritten as a class that runs on the
machine's own clock.

**Differences:** the clock starts at a moment it is given and never looks at the host's; a second has 1000 thousandths
(MAME's has 999); the interrupts for minutes and longer come when that counter turns over; day and month are carried
here.

## Not modelled

- The standby interrupt (register 16h) and the test mode (17h).
- The status bit that tells of a counter changing while it was read: none does here.

The tests are in `tests/`.
