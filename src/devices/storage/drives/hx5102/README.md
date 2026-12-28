<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HX5102

Texas Instruments' HX5102, the Hexbus disk drive: a TMS9995 at 12 MHz, 16K of ROM, 4K of RAM, an Intel 8272A and a TP0370,
with one 5.25-inch drive and a socket for a second. It runs its real program; a console talks to it over the bus
(`src/devices/bus/hexbus`).

Derived from MAME's `src/devices/bus/hexbus/hx5102.cpp` (BSD-3-Clause, Michael Zapf): the memory map, the serial I/O bus's bits,
the wait circuit and the times of the two one-shots.

| Address | What |
|---|---|
| 0000-3FFF | ROM |
| E000-EFFF | RAM |
| F7E0, F7E4, F7E8 | The 8272A's status, data read and data written |
| F7E2, F7EA | Its bytes in DMA mode |
| F7EC | A write holds the processor until the 8272A has a byte or is done |
| F7F0-F7FA | The TP0370 |

- The bytes of a sector go through DMA mode with the processor standing still between them. A one-shot of 0.9 s lets it go again
  if nothing comes.
- It tries single density first, and needs the 8272A to say "no address mark" (MA), not "no data", for a double-density track.
- `step()` runs one instruction and returns its cycles of 3 MHz.

Used by `src/cores/ti998`, whose tests cover it.

`tests/hx5102_tests.cpp` covers the ROM/RAM map, controller register aliases, disk insertion, track access and
savestate continuity without a firmware ROM.
