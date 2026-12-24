<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# AnaDisk dump

Reads the dumps that Sydex's AnaDisk makes (`.dmp`, `.dump`) into the shared flux format. The two disks of the Robotron
A 5105 on TOSEC are in it.

A record for each sector: the cylinder and side it was read from, the cylinder, side, number and size code its ID field
gives, the length of its data (two bytes, low first), and the data. There is no header and no signature, so a file is
taken for one only if its records fill it exactly. The layout was read off those two disks; no code was ported.

The format has no place for errors or for single density: every track is written as double density (MFM).
Nothing writes it. Tests: `[anadisk]` in `../../tests/anadisk_tests.cpp`.
