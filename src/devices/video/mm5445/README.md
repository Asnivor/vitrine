<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MM5445

National's driver for fluorescent displays: 33 outputs, set by one serial line and its clock. Tiger's [K-2-8 of 1981](../../../../docs/k28o.md)
has one for its nine letters.

- `mm5445.h`: `set_data()`, `set_enable()` (the pin, which is active low) and `set_clock()`, which says when a message is complete. A message is
  a 1 and 35 more bits; the first 33 of them go to O1 to O33.

Ported from MAME @ db241df3f0 `src/devices/video/mm5445.cpp` (BSD-3-Clause, hap; `licenses/MAME-handhelds-BSD-3-Clause.txt`). The MM5446 to
MM5448, with 34 and 35 outputs, aren't here.

`tests/mm5445_tests.cpp`: a message, two in turn, the enable.
