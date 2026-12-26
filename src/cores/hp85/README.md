<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HP Series 80 (`hp85`)

Hewlett-Packard's HP-85A: the Capricorn processor, BASIC in ROM, the built-in screen, tape drive and printer, and the
ROM drawer. See [docs/hp85.md](../../../docs/hp85.md) for its status and how to use it.

- `hp85.cpp`: the machine. The memory map, interrupts, keyboard codes, timers and CRT controller follow MAME's
  `src/mame/hp/hp80.cpp` (BSD-3-Clause, F. Ulivi).
- `printer.h`: the thermal printer as rows of dots and lines of text for the host's paper roll, after the same file.
- `tape_slot.h`: the tape drive's media slot: cartridges as HTI files, which a state holds whole once written to.
- `tests/hp85_tests.cpp` (`[hp85]`): BASIC, a program stored on tape and loaded back, a ROM in the drawer, the paper,
  a replay. They need HP's ROMs (`tests/data/local/firmware/hp85/`) and skip without them; `tests/roms/hp85/` runs
  anywhere.

The HP-86B is a second model in the same class (`is86_`): its memory controller, 80-column picture and key caps.

Not here: the HP-87, the I/O modules (HP-IB) and disks.
