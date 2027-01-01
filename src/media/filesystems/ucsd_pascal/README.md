<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# UCSD p-System

The UCSD p-System: 512-byte blocks, a volume entry at block 2 and up to 77 file entries after it. Directory entries
hold first and end blocks, file kind, a name and the bytes used in the last block. Apple II images may use the DOS 3.3
order of sectors.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`ucsd_pascal_damage_tests.cpp`, `ucsd_pascal_edit_tests.cpp` in `tests/unit/media`.
