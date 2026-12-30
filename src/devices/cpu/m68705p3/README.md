<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC68705P3

Motorola's microcontroller with its program in EPROM: `M68705p3<Link>`. The Apple II's mouse card has one.

- The HMOS 6805 (`cpu/m6805/`), 112 bytes of RAM at $10, 2 KB of address space that its program fills from $80.
- Ports A and B of eight lines and C of four, with their direction registers, which read as $FF. Port C's upper four
  bits read as ones.
- The timer counts down and goes on past zero, where it sets its flag and interrupts. The mask option register in the
  program ($784) gives its divider when it says so, else the timer control register does.

**Origin:** written for Vitrine from Motorola's data sheet.

**Left out:** the interrupt pin, the timer's pin as its clock, and programming the EPROM.

**Tests:** `tests/m68705p3_tests.cpp`.
