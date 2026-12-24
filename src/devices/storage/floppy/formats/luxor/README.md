# Luxor ABC disk images

`abc_disk` reads and writes the sector images of the Luxor ABC 80 and ABC 800 family's disks: ABC 830 (40 tracks, one
side, single or double density), ABC 832/834 (80 tracks, two sides) and ABC 838 (8-inch). They have no header, so the
size says which one it is. The two-sided ones usually hold all of side 0 and then all of side 1; in some the two sides'
tracks take turns. An ABC 830 image may have its sectors in DOS's order. Neither is written anywhere, so
`abc_sector_order` takes the order in which the files on the disk make sense, and a disk without any as the usual one.

`abc_dos` reads the directory of ABC-DOS and UFD-DOS, for that and for the media tool. Worked out from the disks in
MAME's software lists:

- DOS counts the sectors of an ABC 830 from track 0's first, with the interleave above. An ABC 832's go up side 0 and
  then side 1. An ABC 838's two sides take turns, and side 0's first track is left out.
- A cluster is one sector on an ABC 830 and four on the others. Two bytes name one: units of eight clusters, then the
  cluster in the unit in the top three bits.
- The directory starts at sector 16 (8 sectors on an ABC 830, 16 on the others), in entries of 16 bytes: the file's first
  cluster, its sectors (0 on an ABC 80's disks), a name of 8 and 3 letters, and a byte that is
  &FF for an ordinary file.
- A file's number is its entry's place in the directory's sector, with the sector's number in the low four bits. Every
  sector of the file starts with that number and its place in the file (two bytes), then 253 bytes of data.
- A file's first sector, number 0, holds &FF and then its parts, two bytes each: a cluster as above, with the number of
  clusters less one in the low five bits. &FF ends the list.

The geometries and the interleave are from MAME's `abc800_dsk.cpp` and `abc800i_dsk.cpp`
(BSD-3-Clause, Curt Coder). Teledisk and ImageDisk files go to their own readers.
