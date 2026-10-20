# Acorn disc images

The BBC Micro's headerless sector images, known by their names (`acorn_formats.{h,cpp}`):
- **DFS:** `.ssd` (one side) and `.dsd` (two, interleaved track by track), in FM with 10 sectors of 256 bytes
  (sectors 0-9). Both sides are formatted with head 0, as DFS formats them.
- **ADFS:** `.ads`, `.adm`, `.adl` and `.adf`, in MFM with 16 sectors of 256 bytes (sectors 0-15).
- **FSD:** sector dumps of protected discs (`.fsd`), with their IDs, sizes and errors.

`load_acorn_disc` builds a `FluxDisk` from one. `acorn_disc_from_flux` writes a disc back in the same layouts:
an FSD goes back as an SSD, or as a DSD when it has two sides. A sector that can't be read is zero. Disks are
written back under decision 20 (`write_disk_image`, `docs/media-queue.md`).

## Where it comes from

- The layouts are as b2 lays them out (`DiscGeometry.cpp`, GPL-3.0).
- FSD: Derived from beebjit by Chris Evans (`disc_fsd.c`, GPL-3.0); see THIRD-PARTY-NOTICES.

## Tests

`src/cores/bbcmicro/tests` (the discs the BBC core catalogues and boots) and
`src/devices/storage/floppy/tests/floppy_tests.cpp` (`write_disk_image`'s choice of format).
