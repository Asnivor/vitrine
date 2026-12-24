# Floppy media

## Holds

- `flux_disk.h`, `flux_disk.cpp`: the mutable flux-disk container, weak-bit RNG, MFM track storage (with optional weak
  cells and optional timing: a flux capture's time at every 64th cell) and written-track savestate data. Weak cells and
  areas without flux read evenly unless the machine calls `WeakBitRng::set_ones_of_16`: the PC does, since *Lemmings*'
  protection wants such an area to be mostly ones.
- `amiga_format.h`, `amiga_format.cpp`: the Amiga's own track layout, reading and building it; from the Amiga Hardware
  Reference Manual.
- `fm_format.h`, `fm_format.cpp`: FM track writing and sector decoding.
- `gcr_disk.h`, `gcr_disk.cpp`: Commodore GCR half-tracks, D64/D71/G64/G71 loading and writing.
- `sony_disk.h`, `sony_disk.cpp`: a variable-speed 3.5" GCR disk as rings of flux cells (the Macintosh), with its
  written tracks in the state.
- `twiggy_disk.h`, `twiggy_disk.cpp`: the first Lisa's 5.25" disk, whose two sides run opposite ways, as rings of flux
  cells.
- `mfm_format.h`, `mfm_format.cpp`: MFM sector structures, track building and sector decoding.

## Used by

The media classes are used by amstradcpc, apple2, c16, c64, cgenie, einstein, enterprise, ibmpc, msx, mtx, mz, oric, sorcerer,
svi, trs80, ti99, vic20 and zxspectrum disk implementations.

## Where it comes from

The files in this folder are Vitrine-owned implementations.

## Tests

The media classes are covered mainly by `src/devices/storage/floppy/tests/floppy_tests.cpp`,
`flux_format_tests.cpp`, `nib_tests.cpp`, `p64_tests.cpp`, `wd1772_tests.cpp`, `wd1793_tests.cpp`,
`upd765_fdc_tests.cpp` and `src/cores/c64/tests/c64_disk_tests.cpp`. Relevant tags include `[floppy]`,
`[floppy][flux]`, `[floppy][nib]`, `[floppy][p64]`, `[floppy][upd765]`, `[floppy][wd1772]` and
`[floppy][wd1793]`.
