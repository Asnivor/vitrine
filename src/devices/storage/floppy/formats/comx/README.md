<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# COMX-35 disks

Raw `.img` files of the disks of the COMX-35's floppy card (a WD1770 in single density): 35 tracks, 16 sectors of 128
bytes numbered from 0, one side or two. They have no header, so their size says what they are; the core reads any other
disk image with `load_disk_image`.

A track is laid out as COMX DOS formats it: a gap of 40 bytes, then the sectors 0, 7, 14, 5 ... with gaps of 11 and 10.

## Where it comes from

Vitrine's own. The layout is the DOS ROM's own format command's.

## Tests

`tests/comx_disk_tests.cpp` (`[comxdisk]`): both sizes there and back, the order of the sectors, and other sizes
refused.
