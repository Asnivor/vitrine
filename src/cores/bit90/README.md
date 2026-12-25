<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Bit Corporation Bit 90

Vitrine's own core, written from Bit Corporation's circuit diagrams, the machine's ROMs and MAME's `coleco.cpp` as a
description of the hardware (BSD-3-Clause; see `THIRD-PARTY-NOTICES.md`). [`docs/bit90.md`](../../../docs/bit90.md) says
how it works, what was checked and what is open.

- `bit90.cpp`: the memory, the ports, the controllers, the memory and printer cards, and the factory.
- `keyboard.cpp`: the matrix, and the keys as they lie on the machine.
- `tests/`: BASIC in both versions, every key, a real tape in real time and accelerated, saving, a cartridge, the
  printer, the reset key and states.
- `tests/roms/bit90/`: our own ROM, run in the place of its three.

The picture is `devices/video/tms9918/`, the sound `devices/sound/sn76489/`.
