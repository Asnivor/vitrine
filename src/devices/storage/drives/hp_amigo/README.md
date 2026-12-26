<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HP Amigo disk unit

A disk unit on the HP-IB as the Series 80's Mass Storage ROM sees one: an HP 82901M, two 5.25-inch drives of 270K
(33 cylinders, 2 heads, 16 sectors of 256 bytes), which identifies itself as 01 04 like the 3.5-inch 9121. It is
Vitrine's own, written at the level of the cable (`hpib_lines.h`): the three-wire handshake, the addressing, the
parallel poll and HP's "Amigo" commands. `amigo_drive.h` lists every command and what it answers.

Written from the Amigo command set as HP's manuals for the 9895A and the 82901 describe it; no code of another
project is in it. **The status bytes' drive type (6) and the details of "first status" are from memory of those
manuals and were not checked against a real unit**: what the HP-86B's ROM makes of them is what the core's tests see.

A disk is its sectors in order, 270336 bytes (`AmigoDrive::Disk`), which is a LIF volume once the machine has
initialised it. The unit keeps the last 512 bytes that went over the cable (`log()`), for looking at a conversation.

Not here: the 8-inch 9895A (1.15 MB) and the hard disks, the unit's self-test and download commands, HP-IB CRC,
errors of the medium (every sector reads), and the time a drive takes.

Tests: `tests/amigo_drive_tests.cpp` (`[amigo]`), a controller's end of the cable in the test.
