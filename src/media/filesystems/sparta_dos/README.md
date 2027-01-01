<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SpartaDOS, SpartaDOS X and BW-DOS (Atari 8-bit)

SpartaDOS on the Atari 8-bit, and BW-DOS and SpartaDOS X after it. Sectors count from 1; sector 1 is about the disk. A
file is a chain of sector maps, each with the next one, the one before and the file's sectors in their order (0: a
gap, all zeros). A folder is a file of 23-byte entries: what it is, its first map, its length, name, date and time;
the first is the folder's own, with the length of the folder and the map of the one it is in. A map of the disk has a
bit for each sector, 1 for a free one.

Files can be read, added, renamed and deleted, and folders made. The disk can be checked for damage (`media/check`).
Tests: `sparta_dos_damage_tests.cpp` in `tests/unit/media`.
