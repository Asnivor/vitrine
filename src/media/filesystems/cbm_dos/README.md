<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Commodore DOS

Commodore DOS on the 1541's, 1571's, 1581's, 8050's and 8250's disks, from the drives' user's guides: a disk is tracks
of 256-byte sectors; a file is a chain of sectors, each starting with the track and sector of the next (or 0 and how
much of this one counts); the directory is such a chain.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`cbm_dos_damage_tests.cpp` in `tests/unit/media`.
