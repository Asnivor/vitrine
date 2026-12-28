<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MOS 6702

A chip that MOS Technology made for the SuperPET alone, so that Waterloo's programs would run on nothing else. A program writes
numbers to it, even and odd by turns (one out of turn is not heard), and reads back a number that depends on all of them.

- Each data line has a shift register that goes round, 1 to 8 bits long. When a line's level differs from the odd number before, the
  bit that comes out turns over; if it is then set, that line's bit of the answer turns over.
- After a reset it answers D6h.

Derived from MAME's `src/devices/machine/mos6702.cpp` (BSD-3-Clause, Curt Coder).

Used by `src/cores/pet`. Waterloo's languages, which ask it at their start, are its test (`pet_drive_tests.cpp`).

Tests: `src/devices/io/mos6702/tests/mos6702_tests.cpp`.
