<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple ProFile

The hard disk of the Apple III and the Lisa: 5 MB or 10 MB behind a controller of its own, on a parallel cable. Written
for Vitrine from Apple's *ProFile Communications Protocol* and the Lisa's boot ROM listing; nothing is ported.

## The drive (`ProfileDrive`)

Four lines beside the eight of data: CMD and PSTRB from the host, BSY and "connected" from the drive.

1. The host pulls CMD. The drive goes busy, with a byte that says what it will do next: 01 take a command, 02 read, 03
   take a block to write, 04 take one to write and check, 06 write it.
2. The host answers 55 and lets CMD go. The drive does it, and is ready again when it has. Any other answer sends it
   back to 01, with the top bit of the first status byte set.
3. The host moves the bytes, a strobe for each: six of command, or 532 of a block, or four of status and then the block.

Block FFFFFF is the drive's name, size and spares, and FFFFFE its buffer. The third status byte's top bit says that
the drive has been reset since the last status.

Timing: 3,600 rpm, 16 sectors a track laid out five apart, 4 heads, and 24 ms for any change of cylinder. The drive
is ready as soon as it has power, where a real one tests itself for over a minute first. Nothing goes wrong on the
disk, so no block is ever spared.

The Lisa 2/10's Widget answers these commands as well. Its own set isn't here.

## The images (`ProfileImage`)

A block is 20 tag bytes, which the Lisa's operating system depends on, then 512 of data. An image without the tags is
of no use.

| Format | Layout |
|---|---|
| Raw | 9,728 or 19,456 blocks of 532 bytes, in the drive's order. Some have the tags last, which the boot block's AAAA tag tells |
| DiskCopy 4.2 | All the data, then all the tags, with the blocks in the Lisa's own order (the Lisa Emulator Project's) |
| BLU | The Basic Lisa Utility's: a block describing the drive, then the blocks in the Lisa's own order, tags last, padded for the serial transfer |

The Lisa's software spaces its blocks five apart itself: for its block 1 it asks the drive for block 5. An image in
the Lisa's own order has this undone as it is read and written; a raw one holds the blocks by the drive's numbers.

A written disk goes back in the format it came in. A blank one is raw.

## Tests

`tests/profile_tests.cpp`: the exchange, a write and its reading back, a refusal, the identity block, the reset flag,
the three formats.
