<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Excalibur 64

The memory map, ports, keyboard matrix and colours come from MAME's `excali64.cpp` (BSD-3-Clause, Robbbert; see
`THIRD-PARTY-NOTICES.md`), checked with the machine's ROM and CP/M. [`docs/excalibur64.md`](../../../docs/excalibur64.md)
says how it works, what was checked and what is open.

- `excalibur64.cpp`: the memory, the ports, the disk board, the picture and the factory.
- `keyboard.cpp`: the matrix, and the keys as they lie on the machine.
- `tests/`: every key, tapes in real time and accelerated, CP/M with a game, writing a disk, and states.
- `tests/roms/excalibur64/`: our own ROM, characters and colours, run in the place of its four chips.
