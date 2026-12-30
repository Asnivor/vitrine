# The Oric's disk images

`oric_formats.{h,cpp}`: the three formats an Oric `.dsk` can be (`load_oric_disk` tells them apart).

- **MFM_DISK** (Euphoric, Oricutron, the Oric community's images): a 256-byte header (`MFM_DISK`, then the
  sides, the tracks and the geometry, 32-bit little-endian words) and each track's 6,250 bytes as the FDC
  reads them, in 6,400-byte slots, side 0's tracks and then side 1's. `A1 A1 A1` becomes three A1 syncs with
  their missing clock, `C2 C2 C2` the index mark's; after an ID mark its 7 bytes, and after a data mark its
  sector, are copied as data whatever they hold. Copy protections that format their own tracks survive. Where a checksum is `F7 F7`,
  the controller's command to write one (*Magnetix*), the real checksum is written.
- **ORICDISK** (the older format): a 256-byte header (`ORICDISK`, the sides, the tracks and the sectors a
  track) and the 256-byte sectors, numbered from 1, laid down as standard MFM tracks.
- **The Jasmin's raw images**: 41 tracks of 17 sectors of 256 bytes, one or two sides, no header; laid down
  with MAME's interleave.
- **Writing back** (`oric_mfm_disk_from_flux`): a disk the machine wrote to, as an MFM_DISK. Each track is read
  as bytes from its first cell, the byte grid moved to each sync it meets (a written sector need not line up
  with the image's bytes).

## Where it comes from

The MFM_DISK reader and the Jasmin layout follow MAME's `src/lib/formats/oric_dsk.cpp` (BSD-3-Clause,
Olivier Galibert; `licenses/MAME-oric-BSD-3-Clause.txt`). The ORICDISK layout is from the images themselves
(TOSEC's `Linker` disk: 1 side, 21 tracks, 17 sectors, 91,648 bytes). The writer is Vitrine's.

Tests: `src/devices/storage/floppy/formats/oric/tests/oric_formats_tests.cpp`
(the in-memory format layouts), and `src/cores/oric/tests/` for Sedoric and Oric DOS disks booting through the Microdisc.
