<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Camputers Lynx's DOS

The Camputers Lynx's own disks, laid out much as Unix has them: blocks of 256 bytes, and a table of numbered records
of 32 bytes, each with a file's kind, its length and four blocks. The blocks have the file's bytes or, in a larger
file, the numbers of 64 more each. Record 3 is the table itself. A folder is a file of names, 28 letters and a
record's number. The blocks of a disk with two sides are all of the first side's, then all of the second's. Worked out
from the disks in MAME's software list. (The Lynx's CP/M disks are [`cpm/`](../cpm/README.md)'s.)

Files can be read, but not changed. The disk can be checked for damage (`media/check`). Tests:
`lynx_dos_check_tests.cpp`, `lynx_dos_damage_tests.cpp` in `tests/unit/media`.
