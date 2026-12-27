<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Luxor ABC 1600

The `abc1600` core.

- `abc1600.cpp`: the board: the 68008 (the core's own copy of Moira, a word as two byte cycles), the memory mapper,
  the Z80 DART (`devices/io/z80dart`), the Z8530 (`devices/io/z8530`), the Z8536 (`devices/io/z8536`), three Z80 DMAs
  (`devices/io/z80dma`, their registers only so far) and the E0516 clock (`devices/io/e0516`).
- `mover.h`, `mover.cpp`: the picture board: the video memory, the mover that copies rectangles in it with its three
  PROMs, the 6845's registers and the picture.
- `keyboard.h`, `keyboard.cpp`: the ABC 99's keys and its two 8035s (`devices/cpu/mcs48`), which run their own programs.

The mapper, the ports and the mover follow MAME's `src/mame/luxor/abc1600.cpp`, `abc1600_mmu.cpp` and `abc1600_v.cpp`,
the keyboard's wiring and matrix `src/devices/bus/abckb/abc99.cpp` (all BSD-3-Clause, Curt Coder). See
`docs/abc1600.md`.
