<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# CP/M

CP/M's filing system as Amstrad's machines have it: the CPC's data and system formats (told by their sector numbers),
and the PCW's and Spectrum +3's, whose first sector describes the disk (the +3 manual's "disk specification"). A disk
is blocks of 1K or more after the reserved tracks, the directory in the first of them; a file is one directory entry
or several, each with the numbers of up to 16 blocks. The disks of
[`devices/storage/floppy/formats/cpm`](../../../devices/storage/floppy/formats/cpm/README.md) say nothing of
themselves, so they are told by a directory in the place where theirs is.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`cpm_damage_tests.cpp` in `tests/unit/media`.
