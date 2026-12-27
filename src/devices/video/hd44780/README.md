<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hitachi HD44780

The character LCD controller of the Psion Organisers (`src/cores/psion2`), and of most small text displays.

- `hd44780.h`, `hd44780.cpp`: ported from MAME `src/devices/video/hd44780.cpp` (BSD-3-Clause, Sandro Ronco;
  `licenses/MAME-psion-BSD-3-Clause.txt`): the address counter's rules, the instructions and how long they take. Vitrine's
  gives the dots of each character to the machine, which knows where they are on its glass.
- `character(line, position)` says which character is shown at a place, for a machine that offers its display as text
  (the CC-40, the TI-74 and TI-95: their tests read it).
- The character generator is a ROM on the chip, 16 bytes a character. `hd44780_a00.bin` was typed in from the data sheet.
- An instruction that comes while the chip is busy is carried out all the same. The later chips' differences, and those
  of the copies, aren't modelled.
- Tests: `tests/hd44780_tests.cpp`, tag `[hd44780]`.
