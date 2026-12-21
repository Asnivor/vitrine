<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# D81

The Commodore 1581's disk image: 80 tracks of forty 256-byte logical sectors (819,200 bytes; 822,400 with a byte of
error codes per sector, which are ignored).

`load_d81` builds the disk the drive turns: each cylinder (track - 1) has two sides of ten 512-byte MFM sectors
numbered 1-10, each physical sector holding two logical ones. The ID's side byte is the physical head's opposite;
side byte 0 holds the track's logical sectors 0-19, side byte 1 sectors 20-39. `to_d81` reads the sectors back as
the drive would (a sector it can't read is zeroes).

**Source:** the layout as VICE's `drive/iec/fdd.c` builds it, which matches real 1581 disks. No code is taken from
VICE.

Unit tests are in `src/devices/storage/floppy/tests/d81_tests.cpp`.
