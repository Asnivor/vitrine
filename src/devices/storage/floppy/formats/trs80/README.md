# The TRS-80's disk images

`trs80_formats.{h,cpp}`: what the TRS-80 emulators keep a disk in.

- **JV1**: 256-byte sectors in their order, ten a track, single density and one side (Model I); track 17 is TRSDOS's
  directory, whose sectors have deleted data marks. It has no mark of its own, only its size.
- **JV3**: a table of 2,901 descriptors (track, sector, flags), then the sectors, both in the order the disk has them.
  Only the sectors that the table lists are put on the disk.
- **DMK**: each track as it was, with a table of where its sector headings are. Single-density bytes are doubled unless
  its flags say otherwise. The track goes on the disk as it is: gaps, sums and data marks too, with single and double
  density on one track where the dump has both. A dump whose reader found its place late in the bytes before a mark has
  rubbish for the first of them; those are put right, so that the controller finds the mark.
- `trs80_disk_from_flux` writes a single-density disk back as JV1 and any other as an extended DSK.

Derived from MAME `src/lib/formats/trs80_dsk.cpp` and `dmk_dsk.cpp` (BSD-3-Clause; Dirk Best, Wilbert Pol, tim lindner).
Moved here from the TRS-80 core on 23 December 2026, for the media tool. Tests: `[trs80]` in
`tests/trs80_formats_tests.cpp`.
