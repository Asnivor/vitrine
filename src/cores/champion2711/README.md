<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Unisonic Champion 2711

`champion2711.cpp` is the whole machine: a CP1610, the AY-3-8800 that shares its 256 bytes of RAM, 2K words of program,
a cartridge of 2K more and the two players' buttons. The memory map, the buttons and the clocks come from MAME's
`src/mame/unisonic/unichamp.cpp` (BSD-3-Clause, David Viens).

See `docs/champion2711.md`. Tests: `tests/champion2711_tests.cpp` (`[champion2711]`) and `tests/roms/champion2711`.
