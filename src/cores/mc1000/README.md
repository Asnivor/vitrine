<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CCE MC-1000 (GEM 1000)

Vitrine's own core, written from the machine's ROM and from MAME's `mc1000.cpp` as a description of the hardware
(BSD-3-Clause, Curt Coder; see `THIRD-PARTY-NOTICES.md`). [`docs/mc1000.md`](../../../docs/mc1000.md) says how it works,
what was checked and what is open.

- `mc1000.cpp`: the memory, the ports, the 555's interrupt and the factory.
- `keyboard.cpp`: the matrix, and the keys as they lie on the machine.
- `tests/`: every key, both tape commands in real time and accelerated, saving, the joysticks, printer and states.
- `tests/roms/mc1000/`: our own ROM, run in the place of its two.

The picture is `cores/shared/vdg_screen.h`; the tapes are `devices/storage/tape/formats/mc1000_tape/`.
