<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# XT fixed disk adapter

`XtFixedDisk` is IBM's Fixed Disk Adapter for the PC and XT (a Xebec 1210) as programs see it: ports 320h to 323h, six-byte
command blocks, a sector buffer, DMA channel 3 and interrupt 5. Western Digital's WD1002A-WX1 and others copied its
registers; the ROM on the board, which the machine maps at C8000h, is what differs.

- **Timing** is an ST-412's: seeks by distance, half a turn before the first sector, and an interleave of three.
- **The disk's own shape** decides what an address means. The parameters a BIOS sends with command 0Ch are taken and
  not used. They, and any other data, are asked for or offered a moment after the
  command (50 microseconds, assumed): IBM's ROM of 1982 takes a request at once for an error.
- Errors: no such drive, no such sector, bad command. The disk itself has none.
- Read long and write long (E5h, E6h), which only diagnostics use, are refused.

Written for Vitrine from IBM's Options and Adapters Technical Reference; nothing is ported.

Tests are in `tests/xt_fixed_disk_tests.cpp` (`[xt_fixed_disk]`).
