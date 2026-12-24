<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Olivetti M20's disks

`m20_disks.{h,cpp}`: PCOS and CP/M-8000 disks of 280K, and the PC disks that the M20's MS-DOS uses.

- **Tracks**: 35 cylinders, two sides, 16 sectors from 1, passing the head as 9, 1, 10, 2 and so on. The first track
  (cylinder 0, side 0) is single density with 128-byte sectors; the others are double density with 256.
- **Plain image** (286,720 bytes): cylinder by cylinder, side 0 then side 1, sectors in order, 256 bytes for each, the
  first track's too. The layout is that of MAME's `m20_dsk.cpp` (BSD-3-Clause, Olivier Galibert).
- **Label**: the first sector describes the volume, with "PCOS" at offset 2C. Ordinary PC floppy controllers can't read
  the single density track, so many dumps have zeros in its place. `load_m20_disk` gives those the label that disks with
  a whole first track have: it is the same on all but two of the ten that were compared, and those two have another.
- **MS-DOS**: 8 or 9 sectors of 512 bytes, one side or two.

Writing back gives a plain image if it holds the disk, else HFE. Not supported: the 640K drives' disks.

Tests: `tests/m20_disk_tests.cpp`.
