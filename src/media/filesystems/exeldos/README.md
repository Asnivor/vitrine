<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ExelDOS (Exelvision EXL 100)

ExelDOS, of the EXL 100's Exeldisk
([`devices/storage/floppy/formats/exeldos`](../../../devices/storage/floppy/formats/exeldos/README.md)). A file's
length is known to the unit of 512 bytes, or by its records.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`exeldos_edit_tests.cpp` in `tests/unit/media`.
