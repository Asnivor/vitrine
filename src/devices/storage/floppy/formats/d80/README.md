<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# D80 and D82

The disk images of Commodore's 8050 (533,248 bytes, one side) and 8250 (1,066,496 bytes, two): 77 tracks a side of 29, 27, 25 and 23
sectors of 256 bytes, nothing else. The second side follows the first.

`load_d80` writes them as the drive would, in GCR, into a `GcrDisk` with one place for each track; `to_d80` reads them back (a sector
that can't be read is zeroes). The speed falls at tracks 40, 54 and 65. The disk's identity is that of its header block (track 39,
sector 0).

Our own code; the layout is what the drives' own ROMs read and write. `tests/d80_tests.cpp` has a round trip of each size.
