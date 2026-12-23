<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apridisk

Reads the `.dsk` images that Apridisk and LibDsk make of the ACT Apricots' 3.5-inch disks: a header of 128 bytes that
starts "ACT Apricot disk image", then items, each a sector, a comment or the name of the program that wrote the file. A
sector is stored as it is, or as a count and a byte.

`parse_apridisk()` gives the sectors in order, with the disk's shape: 70 tracks on one side or 80 on both, 9 sectors of
512 bytes. `load_pc_disk()` knows the format by its header, so every drive for a PC's disks takes it. A disk that was
written to is saved as a plain sector image; the format isn't written.

A sector that the file leaves out reads as zeroes; none of the disks tried but one leaves any out.

Vitrine's own: the layout was read from the images themselves, and checked against MAME's constants. The tests
(`tests/apridisk_tests.cpp`, tag `[apridisk]`) build their images by hand.
