<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# VZ DOS (VTech Laser and VZ)

VZ DOS's disks: 40 tracks of 16 sectors of 128 bytes. The directory is on track 0. A file is a chain of sectors, each
with 126 bytes of it and the track and sector of the next. The sectors of a track are interleaved, and a plain sector
dump may have them in either order; both are read.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`vz_dos_damage_tests.cpp` in `tests/unit/media`.
