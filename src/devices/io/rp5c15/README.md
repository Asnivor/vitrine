<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Ricoh RP5C15 real-time clock

The Sharp MZ-2500's calendar clock (ports with the register number in the high byte of the I/O address).
Thirteen 4-bit BCD clock registers (seconds to tens of years and the day of the week), a second bank of
thirteen alarm registers selected by mode register bit 0, the mode register (13), test (14) and reset (15).

## Where it comes from

Ported from MAME `src/devices/machine/rp5c15.cpp` and `rp5c15.h` by Curt Coder (BSD-3-Clause): the write masks,
the two banks, the alarm comparison and the reset register's alarm clear. The MAME device's timers are replaced by
an `advance(cycles, cycles_per_second)` call from the core; the 32.768 kHz divider, the 16 Hz and 1 Hz square waves
and the calendar live in the state.

## Time

The clock never reads the host's clock. `start("YYYY-MM-DD HH:MM:SS")` loads a fixed date and time (the MZ-2500
core's `rtc_start` sync setting); `advance()` counts emulated cycles. The day of the week is 0 for Sunday.

## Not modelled

As in MAME: 12-hour mode, the test register, the timer reset, and the clock-output pin's selected frequency (its
register is stored but nothing is driven). The `/ALARM` pin's level is kept for tests; the MZ-2500 wiring does
not deliver it as an interrupt in MAME either.

## Tests

`tests/rp5c15_tests.cpp` (`[rp5c15]`): BCD time and leap-year handling, the one-second carry through a leap day,
the two register banks, and a state round trip.
