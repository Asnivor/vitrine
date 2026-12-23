# Luxor ABC disk images

`abc_disk` reads and writes the sector images of the Luxor ABC 80 and ABC 800 family's disks: ABC 830 (40 tracks, one
side, single or double density), ABC 832/834 (80 tracks, two sides) and ABC 838 (8-inch). They have no header, so the
size says which one it is. The two-sided ones hold all of side 0 and then all of side 1. An ABC 830 image may have its
sectors in DOS's order, which the directory's first byte at &810 gives away.

The geometries, the interleave and the test for it are from MAME's `abc800_dsk.cpp` and `abc800i_dsk.cpp`
(BSD-3-Clause, Curt Coder). Teledisk and ImageDisk files go to their own readers.
