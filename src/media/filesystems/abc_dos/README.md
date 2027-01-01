<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ABC-DOS and UFD-DOS (Luxor ABC 80 and ABC 800)

The disks of the Luxor ABC 80 and ABC 800, in ABC-DOS and UFD-DOS. The directory and the files' lists of parts are
read in [`devices/storage/floppy/formats/luxor`](../../../devices/storage/floppy/formats/luxor/README.md) (its README
has the layout); here are their names and contents. A file's length is known in whole sectors only.

Files can be read, but not changed. The disk can be checked for damage (`media/check`). Tests:
`abc_dos_damage_tests.cpp` in `tests/unit/media`.
