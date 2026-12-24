<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NABU PC disk images

The `.img` files of the NABU PC's floppy unit: five sectors of 1024 bytes a track, each cylinder's sides in turn, in
three sizes (200K, 400K and 800K).

- Origin: ported from MAME's `src/lib/formats/nabupc_dsk.cpp` (BSD-3-Clause, Brian Johnson).
- The disks name their format in the gap after track 0's index, which CP/M reads with the WD2797's Read Track. The image
  doesn't hold those bytes, so they are made from its size.
- Tests: `tests/nabu_disk_tests.cpp` (`[nabudisk]`).
