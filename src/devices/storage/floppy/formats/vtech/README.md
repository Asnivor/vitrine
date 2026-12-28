<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# VTech disks

The VTech Laser's and VZ's `.dsk` and `.dvz`: each sector's marks, number and bytes as VZ DOS writes them, from MAME's
`vt_dsk.cpp` (BSD-3-Clause). It was in `src/cores/vtech/disk.cpp`, which still models the drive and writes the images. The
tests are the core's and `tests/unit/media/odd_disk_tests.cpp`. The format layout also has focused in-memory tests in
`src/devices/storage/floppy/formats/vtech/tests/vtech_disk_tests.cpp`.
