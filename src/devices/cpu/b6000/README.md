<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Rockwell B6000 and B6100

The four-bit processors that Rockwell made for Mattel's first electronic games (Auto Race, 1976, Football and the rest), out of its
calculator chip B5000. `B6000<Link>` is a class template over the chip's pins, an instruction at a time.

- `b6000.h`: the processor, derived from MAME's `src/devices/cpu/rw5000/` (BSD-3-Clause, hap; see `THIRD-PARTY-NOTICES.md`). No
  manual of these chips is known; what they do was worked out from the B5000's, from photographs of the dies and from the games.
- `b6000_disassembler.*`: the mnemonics. Vitrine's own.

The two calculator chips A5xxx and B5xxx aren't here. What cells that aren't there give when they are read is a guess (nought).

Tests: `tests/b6000_tests.cpp` (`[b6000]`). The games of `src/cores/b6000` run it too.
