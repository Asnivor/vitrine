<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hard disk images

`DiskImage` is a hard disk of 512-byte sectors for a machine whose controller asks for them by number: the IBM PC and
its compatibles.

- **Plain images** are held in memory, or read from their file as they are used when they are too large (`open_file`).
- **CHD** (MAME's compressed format, through libchdr) gives its own cylinders, heads and sectors. One that only has the
  changes to a parent can't be opened.
- **The shape** of a plain image comes from the partition table, whose entries end at the end of a cylinder, else from
  the size.
- **Writes** stay in memory beside the image: it is what a savestate carries, and `contents()` puts them in.

The controllers that use it have folders of their own: `at_fixed_disk/`, `xt_fixed_disk/` and `wd1002/` (the Kaypro
10's).

Written for Vitrine; nothing is ported. Tests are in `tests/`.

In folders of their own: the controllers of the PC/XT and the AT (`xt_fixed_disk`, `at_fixed_disk`), Hitachi's for the
Archimedes (`hd63463`), and Apple's
ProFile, which has blocks of 532 bytes and images of its own (`profile`).
