<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Commodore's dual drives

The 4040, 8050 and 8250: two drives in one case on the IEEE-488 bus, with two 6502s that run their own ROMs. One, "the DOS", talks to
the bus and keeps the files; the other, the controller, turns GCR into bytes and moves the heads. They take turns at 4K of shared RAM,
where the first leaves jobs for the second.

| | 4040 | 8050 | 8250 |
|---|---|---|---|
| Disk | D64, 35 tracks | D80, 77 tracks | D82, 77 tracks of two sides |
| DOS | 2.0, 12K | 2.7, 16K | 2.7, 16K |

- The bus and the lamps are on two 6532s, the controller's jobs on a 6522 and a 6530, whose 1K of ROM it starts from.
- The encoder's ROM (901467) turned out to be Commodore's plain GCR, so it is a table here and not firmware.
- The 6522's interrupt goes nowhere: the controller polls its flag.
- The 4040 counts its motors' four phases in binary, the others in Gray code.
- The 8250's two sides are chosen by the 6530's PB4, and its PB6 says that there are two.
- `insert` keeps the write-protect sensor dark for a moment, which is how the drive notices a new disk.

Derived from MAME's `src/devices/bus/ieee488/c2040.cpp`, `c2040fdc.cpp`, `c8050.cpp` and `c8050fdc.cpp` (BSD-3-Clause, Curt Coder), and
compared with the two controllers' ROMs.

`tick(lines)` is one cycle of 1 MHz; the machine joins `lines()` with its own. Not done: the 2040 and 3040 (their DOS 1), the 8250LP
and SFD-1001 as such, and disks that carry more than sectors.

Used by `src/cores/pet`, whose `pet_drive_tests.cpp` formats, writes and lists disks on them.
