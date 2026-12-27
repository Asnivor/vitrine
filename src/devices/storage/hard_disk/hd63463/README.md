<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hitachi HD63463

A hard disk controller for ST-506 drives, on a 16-bit bus. Acorn's Archimedes 440, 410/1, 420/1 and 440/1 have it.

- **Commands**: Specify, Seek, Recalibrate, Polling, Check Drive, Read, Check, Compare and Write Data, Read Erroneous Data,
  Read and Find ID, Write Format, the ones for the buffers, Test, Recall and Abort. Read ID Skew, Write Format Skew and any
  other code end as invalid.
- **The two buffers** of 256 bytes take turns between the drive and the host. With sectors of 256 bytes a slow host is never
  too late: the sector waits for the next turn of the disk. A longer sector ends with an overrun.
- **Time** is in the chip's own clocks. The disk turns at 3600 rpm and its sectors come round one after the other without
  interleave. A seek takes as long as the step pulses that Specify asks for, and with fast ones the drive's own time: 3 ms
  and 0.1 ms a cylinder, as a drive of the late 1980s.
- **The drive** is lent by the machine (`Hd63463::Disk`): its shape, and reading and writing a sector. An image has no room
  for a track's IDs, so every sector has the ID of its place. Formatting fills the sectors with 4Eh.
- **The error correction** has nothing to correct. The 5 MB/s drive interface isn't there, nor the mode in which the
  drive's sectors go to the buffers without DMA and an interrupt for each.

Written for Vitrine from Hitachi's *8/16-Bit Peripheral LSI Data Book* (1987), pages 404 to 450, and checked with the ADFS of
RISC OS 2.01 and 3.11. Nothing is ported. The tests are in `tests/`.
