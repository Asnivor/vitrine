<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CCVF

"Compucolor Virtual Floppy Disk" images, the format in which the Compucolor II's disks were kept. The file is text:

- the line `Compucolor Virtual Floppy Disk Image`, then `Label` lines;
- for each of the 41 tracks, `Track <number>` and 60 lines of 64 hexadecimal digits: 1920 bytes.

The Compucolor wrote its serial port's signal straight to the disk, at 76800 bits a second and 300 turns a minute, so a
track is 15360 bits. A bit in the file is the level of the line for one bit's time, the first in bit 0 of the first
byte.

`read_ccvf()` keeps the levels and the heading, and `write_ccvf()` writes them back. Ported from MAME's
`src/lib/formats/ccvf_dsk.cpp` (BSD-3-Clause, Curt Coder; `licenses/MAME-usgames-BSD-3-Clause.txt`).
