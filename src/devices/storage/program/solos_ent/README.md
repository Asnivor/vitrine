<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ENT programs

Programs for the Processor Technology Sol-20 as text, the way they were sent over its serial port: SOLOS's ENTER command and
what it reads until a slash. `read_solos_ent()` gives the parts of memory it fills. Commands after the slash are left out.

Written for Vitrine from SOLOS's own code. Tests: `tests/solos_ent_tests.cpp` (`[solos_ent]`).
