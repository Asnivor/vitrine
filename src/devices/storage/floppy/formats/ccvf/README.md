<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CCVF

"Compucolor Virtual Floppy Disk" images, the format in which the Compucolor II's disks were kept. The file is text:

- the line `Compucolor Virtual Floppy Disk Image`, then `Label` lines;
- for each of the 41 tracks, `Track <number>` and 60 lines of 64 hexadecimal digits: 1920 bytes.

The Compucolor wrote its serial port's signal straight to the disk, at 76800 bits a second and 300 turns a minute, so a
track is 15360 bits. A bit in the file is the level of the line for one bit's time, the first in bit 0 of the first
byte.

## What is on the disk

The machine's File Control System (FCS) uses tracks 1 to 40, with ten sectors of 128 bytes each. A sector is the characters
55h, track, sector and a check, two or three of FFh, 5Ah, the bytes and a check: the CRC-CCITT from FFFFh on, its high byte
first, with the 55h or 5Ah in it. `read_fcs_sectors()` finds them.

A block is a sector, counted from track 1's first. The directory is at block 0: each of its blocks has its number, the last
one's number and six entries of 21 bytes, which `read_fcs_directory()` lists:

| Byte | |
|---|---|
| 0 | 41h the volume's name, 03h a file, 01h the free space at the end |
| 1 to 9 | the name, six characters and three |
| 10 | the version |
| 11, 13 | the first block, and how many |
| 15 | the bytes in the last one |
| 16, 18 | the load and start addresses |

This was worked out from the images themselves. Of the 266 in MAME's software list, 249 read without a fault.

`read_ccvf()` keeps the levels and the heading, and `write_ccvf()` writes them back. Ported from MAME's
`src/lib/formats/ccvf_dsk.cpp` (BSD-3-Clause, Curt Coder; `licenses/MAME-usgames-BSD-3-Clause.txt`).
