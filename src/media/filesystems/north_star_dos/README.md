<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# North Star DOS

North Star DOS: the directory fills the first four sectors, of 256 bytes in single density and 512 in double. Each
entry is 16 bytes: an 8-letter name, the first sector, the length in sectors, a type, whose top bit says double
density, and for a program its sectors in use (BASIC) or its address (machine code). Entries at sector 0 are labels,
which people used to name their disks.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`north_star_dos_damage_tests.cpp` in `tests/unit/media`.
