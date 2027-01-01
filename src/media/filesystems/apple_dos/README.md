<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Apple DOS 3.3

Apple DOS 3.3: 35 or more tracks of 16 sectors of 256 bytes, a table of contents and the catalogue on track 17, and
for each file a list of its sectors. From Beneath Apple DOS (Worth and Lechner). The Agat has the same on its 840K
disks, with 160 tracks of 21 sectors.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`apple_dos_damage_tests.cpp` in `tests/unit/media`.
