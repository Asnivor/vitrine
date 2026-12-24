<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# VTech Laser 350, 500 and 700

The memory banks, ports, keyboard matrix, colours and picture layout come from MAME's `vtech2.cpp` (GPL-2.0-or-later,
Juergen Buchmueller; see `THIRD-PARTY-NOTICES.md`); the disk interface, the tapes and everything about time are Vitrine's
own work with the machine's ROM and its owners' documents. [`docs/laser500.md`](../../../docs/laser500.md) says how it
works, what was checked and what is open.

- `laser500.cpp`: the memory, the ports, the picture and the factory.
- `disk_unit.cpp`: the disk interface and its two drives.
- `keyboard.cpp`: the matrix, and the keys as they lie on the machines.
- `tests/`: the three models, every key, tapes in real time and accelerated, programs, disks read and written, the
  joysticks, printer and states.
- `tests/roms/laser500/`: our own ROM and characters for the three models, run in the place of theirs.

The tapes are `devices/storage/tape/formats/laser500_tape/`, the disks `devices/storage/floppy/formats/laser_nic/`.
