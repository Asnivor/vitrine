<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# X68000 disk images

- **DIM** (`.dim`), what DIFC.X makes: a 256-byte header (the type in byte 0, a flag for each track from byte 1, "DIFC HEADER" at AB, a comment at
  C2), then the tracks. The types' layouts are MAME's (`src/lib/formats/dim_dsk.cpp`, BSD-3-Clause); only type 0, eight sectors of 1,024 bytes, has
  been tried on real images. A file shorter than its type's full length holds only the flagged tracks.
- **XDF**, **HDM** and **2HD**: the same disk's 1,261,568 bytes without a header.

Both become cell-level tracks a 360 rpm revolution long at 500 kbit/s, and are written back in the form they came in. D88 has its own folder;
`with_full_2hd_tracks` gives its tracks their length.

Tests: `src/devices/storage/floppy/formats/x68000/tests/x68000_formats_tests.cpp`.
