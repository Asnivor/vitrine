<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Microsoft's disk BASICs (Color Computer, Thomson, FM-7, PC-88, PC-98)

The disk BASICs that Microsoft wrote for the Tandy Color Computer, Thomson's computers, Fujitsu's FM-7 and NEC's PC-88
and PC-98. They lay a disk out alike: a table with a byte for each block, which holds the number of the file's next
block, or C0h and a count of sectors for its last one, FEh for a block that no file may have or FFh for a free one;
and a directory of entries of 16 or 32 bytes, in which 00h marks a deleted file and FFh the end. What differs is in
`kLayouts`. Worked out from the disks themselves.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`disk_basic_damage_tests.cpp` in `tests/unit/media`.
