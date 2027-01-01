<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TRSDOS and LDOS (TRS-80)

The TRS-80's: TRSDOS 2.3 and 6, LDOS and the systems like them, and the Model III's TRSDOS 1.3. Sectors of 256 bytes,
given out in granules of a few. The boot sector says which cylinder has the directory: its first sector is a map of
the granules, with the disk's name and date, its second the names' hashes, and the rest the entries, of 32 bytes (48
in TRSDOS 1.3). An entry has the file's attributes, the bytes used in its last sector, its name, how many sectors it
has, and its parts: a cylinder, the granule it starts at and how many there are. More parts go in a second entry.
NEWDOS/80 counts in units of ten sectors or more in place of cylinders. Worked out from the disks in the TOSEC
collection.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`trs_dos_damage_tests.cpp` in `tests/unit/media`.
