# The Exidy Sorcerer's disk images

`sorcerer_formats.{h,cpp}`: the 332,640-byte `.dsk` images of the Sorcerer's Micropolis disk controller.

- **Layout**: 77 tracks, one side, 16 sectors of 270 bytes a track. Each 270-byte record is `&FF`, the track
  number, the sector number, ten zeroes, the 256-byte data field, and a checksum byte. The checksum is the sum of
  the 268 bytes after the marker with carry from one byte to the next (CP/M's BIOS sums them with `ADC`; seen in
  the disk's boot stub and in the BIOS's write routine). The layout and geometry are from MAME's
  `src/lib/formats/sorc_dsk.cpp` (BSD-3-Clause, copyright-holder Robbbert).
- **In the shared disk model**: the format keeps the 256-byte data fields in ordinary FM sectors (sector IDs 0-15,
  256 bytes) on 77 single-sided tracks, so the shared analysis, disk panel and `vitrine-cli disk-info` can read the
  disk. The Micropolis controller in the Sorcerer core rebuilds the 270-byte records when it reads a sector, and
  splits the 270-byte record CP/M writes back into the data field and track for the shared model.
- **`sorcerer_disk_from_flux`** writes the disk back as a 332,640-byte `.dsk` image.

Origins: MAME `src/lib/formats/sorc_dsk.cpp` (BSD-3-Clause, Robbbert); the checksum and the write-back are
Vitrine's own. Tests: `src/devices/storage/floppy/formats/sorcerer/tests/` (synthetic images) and the Sorcerer
core's disk tests (real CP/M disks).
