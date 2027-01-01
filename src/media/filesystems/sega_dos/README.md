<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sega Disk BASIC (SF-7000)

Sega's Disk BASIC for the SF-7000: a 3-inch disk of 160 KB in blocks of 1 KB. Track 20 has the directory, entries of
16 bytes with a name, a full stop, an extension and the first block; and after it a table with a byte for each block:
the next one, or C1 to C4 for the last, with that many sectors of 256 bytes in use. FE is a block that no file may
have, FF a free one. A file's length is known only to the sector. Worked out from the discs in MAME's software list.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`sega_dos_check_tests.cpp`, `sega_dos_damage_tests.cpp` in `tests/unit/media`.
