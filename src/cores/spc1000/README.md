<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Samsung SPC-1000

Vitrine's own core, written from the machine's ROM and from MAME's `spc1000.cpp` as a description of the hardware
(BSD-3-Clause, Miodrag Milanovic and Robbbert; see `THIRD-PARTY-NOTICES.md`). [`docs/spc1000.md`](../../../docs/spc1000.md) says how it works,
what was checked and what is open.

- `spc1000.cpp`: the memory, the ports, the VDP unit and the factory.
- `keyboard.cpp`: the matrix, and the keys as they lie on the machine.
- `tests/`: every key, tapes in real time and accelerated, saving, the VDP unit, joystick, printer and states.

The picture is `cores/shared/vdg_screen.h`; the tapes are `devices/storage/tape/formats/spc1000_tape/`.
