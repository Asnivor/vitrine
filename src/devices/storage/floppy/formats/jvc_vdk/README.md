<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# JVC and VDK disk images

The Dragon's and the Tandy Color Computer's disk images (`cores/dragon`):
- **VDK**, PC-Dragon's: a header ("dk", its length, the version, cylinders, sides, write protect, an optional
  name), then 18 sectors of 256 bytes a track, the sides of each cylinder together.
- **JVC** (Jeff Vavasour's, the Dragon's .DSK): raw sectors after an optional header of 0-5 bytes (the file's
  length modulo 256): sectors a track, sides, the size code, the first sector's number, the attribute flag.

The layouts are those **XRoar**'s `vdisk.c` reads (the VDK header after PC-Dragon II's source; the JVC header and
its rule that more than 88 single-sided tracks means two sides). The code is Vitrine's own. A headerless image of
360K is taken as 40 tracks two-sided when its DragonDOS directory (track 20, sector 1: &FC the tracks, &FD 36
sectors a cylinder) or OS-9's first sector (&10 bit 0) says so, else 80 single-sided.

Each track is built as an MFM track (devices/storage/floppy/media) with a gap 3 of 24 (DragonDOS's). Written
back: VDK as VDK (Vitrine's header), DSK/JVC as headerless JVC (a two-byte header for two sides).

Tests: `src/devices/storage/floppy/formats/jvc_vdk/tests/jvc_vdk_tests.cpp` (the format layouts and
geometry rules), and `src/devices/storage/floppy/tests/jvc_vdk_tests.cpp`.
