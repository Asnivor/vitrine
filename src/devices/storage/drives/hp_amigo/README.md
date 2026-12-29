<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HP Amigo disk unit

A disk unit on the HP-IB as the Series 80's Mass Storage ROM and the HP 150 see one: an HP 82901M, two 5.25-inch drives
of 270K (33 cylinders, 2 heads, 16 sectors of 256 bytes), which identifies itself as 01 04 like the 3.5-inch 9121, or
another by its `Model`: the 9133XV's hard disk of 14.5 MB (01 0F, 306 cylinders, 6 heads, 31 sectors). It is
Vitrine's own, written at the level of the cable (`hpib_lines.h`): the three-wire handshake, the addressing, the
parallel poll and HP's "Amigo" commands. `amigo_drive.h` lists every command and what it answers.

Written from the Amigo command set as HP's manuals for the 9895A and the 82901 describe it; no code of another
project is in it. The status bytes' drive type (6) and the details of "first status" are from memory of those
manuals and were not checked against a real unit.

**Seen to work with the HP-86B's ROMs** (2026-12-26, the cable's bytes read from the log): the look for a program at
power-on with and without a disk (Identify, Seek, Read on secondary 0A, DSJ, Request status); `INITIALIZE` (Format
on secondary 0C with the fill DB, then Verify of 7F00 sectors and Request logical address, by which the ROM measures
the disk, then the directory written on secondary 09); `STORE`, `LOAD` and `CAT`. The ROM polls in parallel after
each step. What it never sent, and so is untried: Initialise (0B, 2B), Set address record, Cold load read, End.

**And with the HP 150's** (2026-12-29): MS-DOS 2.11 and 3.20, reading and writing. EOI comes with the last byte of an
identity, an address or a DSJ, but not of a status or a sector: HP's ROM takes it there for an error.

`hp150_disk.h` tells an HP 150's MS-DOS disk by its first sector.

A disk is its sectors in order, 270336 bytes (`AmigoDrive::Disk`), which is a LIF volume once the machine has
initialised it. The unit keeps the last 512 bytes that went over the cable (`log()`), for looking at a conversation.

Not here: the 8-inch 9895A (1.15 MB), the double-sided 9122, the unit's self-test and download commands, HP-IB CRC,
errors of the medium (every sector reads), and the time a drive takes.

Tests: `tests/amigo_drive_tests.cpp` (`[amigo]`), a controller's end of the cable in the test.
