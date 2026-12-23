<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Commodore 65

The Commodore 65 (C64DX), the prototype of 1990 and 1991, in NTSC and PAL. See [`docs/c65.md`](../../../docs/c65.md) for
the settings, firmware, hardware, tests and open items.

## Where it comes from

Vitrine's own, from Commodore's "C64DX System Specification" (March 1991). MAME's `c65.cpp` (BSD-3-Clause) and Xemu's
Commodore 65 (GPL-2.0-or-later) were read to settle what the specification leaves open. No code comes from either.

| File | What it holds |
|---|---|
| `c65.cpp/.h` | Factory, settings, ROM versions, controls, media, debugging services, picture and sound |
| `machine.cpp/.h` | The board: memory map, I/O, interrupts, the serial bus, and the time the processor and DMA get |
| `osk.cpp/.h` | The on-screen keyboard's 77 keys |
| `tests/` | Boot on every ROM, C64 mode, disks, programs, savestates, sound length |

The chips are in `src/devices`: `cpu/csg4510`, `video/vic3`, `io/f018`, `io/uart4510`,
`storage/floppy/controllers/f011`, and the C64's CIA, SID, 1541 and 1581. The cartridges, the key names and the program
files come from `src/cores/c64`.
