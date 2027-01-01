<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# QDOS and SMSQ/E (Sinclair QL)

The Sinclair QL's files: QDOS's and SMSQ/E's floppies ("QL5A", "QL5B") and microdrive cartridges. A file is a number,
and its blocks are wherever the map says that number is; file 0 is the directory, an entry of 64 bytes for each file
in order of number. A file starts with an entry of its own: on a cartridge a copy, which also says what sort of file
it is; on a floppy the name alone. From the QL's Technical Guide, the disks themselves, and what a QL and its Trump
Card write.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`qdos_damage_tests.cpp` in `tests/unit/media`.
