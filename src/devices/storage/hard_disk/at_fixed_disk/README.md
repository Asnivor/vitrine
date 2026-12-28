<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# AT fixed disk interface

`AtFixedDisk` is the hard disk interface of the PC AT and what came after it, for up to two drives: ports 1F0h to 1F7h and
3F6h, interrupt 14, and a data register of 16 bits that the processor reads and writes itself.

- **`kWd1003`** is IBM's adapter: restore, seek, read, write, verify, format a track, diagnose and set the drive's
  parameters.
- **`kIde`** adds what two IDE drives do themselves: identify, blocks of several sectors, logical block addresses, and
  the power commands, which change nothing.
- **Geometry.** The system says how many heads and sectors it will use, and an address counts through the image's
  sectors by them, so an image needn't have the shape of the drive that the BIOS believes in.
- **Timing** is a drive's of about 1990: 3600 rpm, 4 to 35 ms a seek, the sector's turn to come round. The sectors of one
  command follow each other without a missed turn, as if the interleave were always right.
- Errors: no such sector, no such command. The disk itself has none, and formatting a track leaves its data as it is.

Written for Vitrine from the WD1003-WA2 manual, IBM's AT Technical Reference and the ATA standard; nothing is ported.
Tests are in `tests/at_fixed_disk_tests.cpp` (`[at_fixed_disk]`).
