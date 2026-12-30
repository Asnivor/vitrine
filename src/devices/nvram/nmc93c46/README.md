<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NMC93C46

National Semiconductor's 1024-bit serial EEPROM, 64 words of 16 bits, written from its data sheet ("NMC93C06/C46
1024-Bit Serial Electrically Erasable Programmable Memories"). The Tandy 1000 HX keeps its start-up settings in one.

- `set_lines(select, clock, data)` takes the three wires as the machine drives them; `output()` is the fourth.
- All seven instructions are there. A write or an erase takes effect when the chip is deselected, at once: the data
  sheet's 10 ms at most are not waited for, and the ready line always says ready.
- `Organisation::kBytes` is a chip whose ORG pin makes it 128 bytes: Capcom's boards of 1992 and 1993 have one
  (`cpschanger`).
- `words()` and `set_words()` are for the machine's `SaveRam`.

Tests: `tests/nmc93c46_tests.cpp` (`[nmc93c46]`).
