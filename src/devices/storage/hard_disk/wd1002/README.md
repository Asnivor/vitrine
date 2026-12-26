<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# WD1002-HD0

`Wd1002` is Western Digital's controller board for an ST-506 hard disk, as the Kaypro 10 has it: a WD1010 with a buffer
of one sector, on eight ports of a Z80. The CPU moves the data itself (`INIR`, `OTIR`) and polls the status.

- **Commands**: restore, seek, read, write, scan ID and format a track; reads and writes of several sectors with the M
  bit. Any other aborts.
- **One drive** is there whatever number is selected: the Kaypro's software selects drive 1. With no disk attached the
  drive isn't ready, and every command aborts.
- **Shape**: the image's own (`DiskImage::shape`). `first_sector` is the lowest sector number: the Kaypro counts from 0.
- **Timing** is a 10 MB drive's of 1983: 3600 rpm, 5 ms to settle and 0.8 ms a cylinder. A read or write waits half a
  turn on average.
- **Formatting** fills the track with E5h. The interleave in the buffer is not kept, nor are sectors marked bad: an image
  has no room for either.
- **A WD1010 with a buffer that the program looks after** (`set_buffer_by_hand`), as on Digital's card for the Rainbow: it
  waits for `buffer_ready` before it writes and at the end of a read, `interrupt()` says that a command ended, and status
  bit 1 that one is in progress. `set_shape` is for a disk whose image doesn't tell how the machine divides it.
- The error-correcting code has no errors to correct.

Written for Vitrine from what the Kaypro 10's ROM (81-188) and its formatter do, and from Western Digital's
descriptions of the registers; how the buffer and its counter work together was checked against MAME's `kaypro.cpp`.
Nothing is ported. The tests are in `tests/`.
