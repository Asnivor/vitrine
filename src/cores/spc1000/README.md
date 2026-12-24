<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Samsung SPC-1000 and SPC-1500

The SPC-1000 is Vitrine's own core, written from the machine's ROM and from MAME's `spc1000.cpp` as a description of the hardware
(BSD-3-Clause, Miodrag Milanovic and Robbbert; see `THIRD-PARTY-NOTICES.md`). [`docs/spc1000.md`](../../../docs/spc1000.md) says how it works,
what was checked and what is open.

- `spc1000.cpp`: the memory, the ports, the VDP unit and the factory.
- `spc1500.cpp`, `spc1500_video.cpp`: the SPC-1500, ported from MAME's `spc1500.cpp` (BSD-3-Clause, Miso Kim).
- `keyboard.cpp`: both matrices, and the keys as they lie on the machines.
- `tests/`: every key, tapes in real time and accelerated, saving, the VDP unit, joystick, printer and states.
- `tests/roms/spc1000/`: our own ROMs for both machines, run in the place of theirs.

The picture is `cores/shared/vdg_screen.h`; the tapes are `devices/storage/tape/formats/spc1000_tape/`.
