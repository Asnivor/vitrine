<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# IQD

The IQ 151's disk image: the sectors alone of an 8-inch disk in IBM's 3740 format, one side of 77 tracks of 26 FM
sectors of 128 bytes, numbered from 1 (256,256 bytes).

`flux_from_iqd` builds the disk the drive turns, at 250 kbit/s and 360 turns a minute; `iqd_from_flux` reads the sectors
back as the drive would (one it can't read is zeroes).

**Source:** the layout is documented by MAME (`src/lib/formats/iq151_dsk.cpp`, BSD-3-Clause) and seen in the images. No
code was taken.

Tested with the IQ 151's core (`[iq151]`).
