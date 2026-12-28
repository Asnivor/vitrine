<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# DL1416

Litronix's display of four sixteen-segment characters with their own memory, decoder and driver. Rockwell's AIM 65 has
five of them in a row.

- Origin: MAME `src/devices/video/dl1416.cpp` (BSD-3-Clause, Dirk Best and Vas Crabb), rewritten as a plain class. The
  segment table is MAME's; the segments' numbering is drawn in `dl1416.h`.
- The machine gives the pins' levels with `set_pins()` and reads what each character shows with `segments()`, or its code
  with `code()`.
- The part is the DL1416T, whose cursors are written one at a time with the character's address.
- Tests: `tests/dl1416_tests.cpp` (`[dl1416]`).
- `segments_of(code)` serves the DL1414 too, which has the same characters but no cursor, no select line and no latch for the
  address. Its decimal point isn't drawn.
