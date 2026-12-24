<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The 15IE's processor

The processor of the 15IE-00-013 terminal (`src/cores/dvk`), a board of TTL chips. `Ie15<Link>` is a class template over the
terminal's ports.

Ported from MAME's `src/devices/cpu/ie15/ie15.cpp` (Sergey Svishchev, BSD-3-Clause); see `THIRD-PARTY-NOTICES.md`.

## Not certain

MAME's own open questions hold here too:

- Every instruction takes one clock of 3.08 MHz.
- How the flags are set by every instruction, and what `ota` really puts on the bus, hasn't been checked on a terminal.

## Tests

`tests/ie15_tests.cpp` (`[ie15]`): arithmetic and its flags, skips over instructions of one and two bytes, jumps, the banks.
