# PC-98 disk images

`read_pc98_disk()` turns any image of a PC-98 floppy into flux, with the density it was recorded at:

| Density | Bit rate | Revolution | Sectors |
|---|---|---|---|
| 2HD, 1.2 MB | 500 kbit/s | 360 rpm | 8 of 1024 bytes on 77 cylinders (MS-DOS), 15 of 512, or 26 of 256 with a single-density first track (N88-BASIC) |
| 2DD, 640 or 720 KB | 250 kbit/s | 300 rpm | 8 or 9 of 512 bytes, or 16 of 256 |
| 1.44 MB | 500 kbit/s | 300 rpm | 18 of 512 bytes |

Formats:

- **Headerless sectors** (`.hdm`, `.tfd`, `.xdf`, `.dup`, `.2hd`, `.flp`, `.img`), told by their size.
- **FDI** from Anex86: a header of eight words and then the sectors. (Not the Spectrum's FDI.)
- **NFD** from T98-Next, revisions 0 and 1: every sector's ID, density, mark and the controller's result. Revision 1 can
  hold several readings of a sector, which become weak bits. Its READ DIAGNOSTIC records are passed over.
- **DCP and DCU** from Disk Copy Plus and Disk Copy Universal: a type, a map of the tracks that are there, and those
  tracks.
- **D88** under its several names (`.d88`, `.88d`, `.98d`, `.d98`), through [`../d88`](../d88/README.md).
- **Flux and other track images** that the shared code reads (HFE, SCP and so on).

Raw and FDI images are written back in kind. Anything else, or a disk that has been formatted differently since, is saved
as a D88.

The layouts come from Neko Project II kai's `diskimage/fd/fdd_xdf.c`, `fdd_dcp.c` and `fdd_nfd.c` (BSD-3-Clause).

Tests: `tests/pc98_formats_tests.cpp`, `[pc98][floppy]`.
