# CP/M machines' disks

`cpm_disks.{h,cpp}`: how the disks of the machines below are laid out, the plain images of
their sectors, and the filing system's shape on them. The cores and the media tool share it.

| Format | Tracks | Sectors | Before the directory | Blocks |
|---|---|---|---|---|
| Osborne, double density | 40, one side | 5 of 1024, from 1 | 3 tracks | 1K |
| Osborne Vixen | 40, two sides | 5 of 1024, from 1 | 2 tracks | 2K |
| Osborne, single density (FM) | 40, one side | 10 of 256, from 1; files skip every other sector | 3 tracks | 2K |
| Kaypro II | 40, one side | 10 of 512, from 0 | 1 track | 1K |
| Kaypro 4 and 10 | 40, two sides | 10 of 512, from 0 on side 0 and 10 on side 1, whose IDs also say side 0 | 1 track | 2K |
| Epson QX-10 | 40, two sides | 10 of 512, from 1; the first two cylinders have 16 of 256 | 2 cylinders | 2K |
| Epson QX-10, z88dk | 40, two sides | 10 of 512, from 1; the first two cylinders have 16 of 256 | 2 cylinders | 2K, with 64 directory entries |
| Epson QX-16, TPM-III | 80, two sides | 10 of 512, from 1; the first track has 16 of 256 | 4 tracks | 2K, with six for the directory; each fourth entry has the dates of three |
| Osborne Vixen | 40, two sides | 5 of 1024, from 1 | 2 tracks | 2K |
| Zorba | 40, two sides | 10 of 512, from 1, and from 11 on side 1, whose IDs say side 0 | 2 tracks | 2K |
| Tiki 100, 400K | 40, two sides | 10 of 512, from 1 | 2 tracks | 2K |
| Tiki 100, 200K | 40, one side | 10 of 512, from 1 | 2 tracks | 1K |
| Tiki 100, 800K | 80, two sides | 10 of 512, from 1 | 2 tracks | 2K |
| Tiki 100, single density (FM) | 40, one side | 18 of 128, from 1; files take every fifth | 3 tracks | 1K |
| Research Machines 380Z, single density (FM) | 40, one side | 16 of 128, from 1; files take every third | 3 tracks | 1K |
| alphaTronic PC | 40, two sides | 16 of 256, from 1 | 2 cylinders | 2K |
| IQ 151 (FM) | 77, one side | 26 of 128, from 1; files take every sixth | 2 tracks | 1K |
| Profi, 800K | 80, two sides | 5 of 1024, from 1; the first track's last is 9 | none | 2K |
| Robotron A 5105, 800K | 80, two sides | 5 of 1024, from 1 | 2 cylinders | 2K |
| Juku | 80, two sides: files have all of side 0 before side 1 | 10 of 512, from 1; files skip every other sector | 2 tracks | 4K |
| HC, CP/M 720K | 80, two sides | 9 of 512, from 1; files take every other | 4 tracks | 2K |
| HC, CP/M 360K | 40, two sides | 9 of 512, from 1; files take every other | 2 tracks | 2K |
| Philips P2000C | 80, two sides | 16 of 256, from 1 | 2 tracks | 4K |
| HC BASIC, 640K and 320K | 80 or 40, two sides | 16 of 256, from 1; files take every other | none | 2K, always two-byte numbers |

- **HC BASIC's files** (`hc_basic`) have names of eleven letters of any case and start with the nine-byte header of
  Sinclair's Interface 1. The description of all four is George Chirtoaca's (HCDisk).

- **Where it was read from**: the machines' own system disks (ImageDisk images of Osborne's CP/M 2.2, Kaypro's CP/M 2.2F
  and 2.2G, Epson's CP/M 2.2 of 1983, the IQ 151's system disks, the A 5105's of Ulrich Zander's and the Juku's program
  disks); the Tiki's from MAME's `tiki100_dsk.cpp` and disks of each size, the 380Z's from an ImageDisk image of its
  CP/M 1.4, the alphaTronic's from a Teledisk image of its CP/M 2.2. The sectors' order round the track is those disks'.
- **Each format names its machines** (`machines`, between spaces), and a core and `media/registry` look only among
  their own. A new machine's row changes nothing for the others there. `read_cpm_disk` and the media tool look through all
  of them: first for one that the whole disk has the shape of, then for one that most of it has or that a cut image fits.
- **A plain image** has the sectors alone, a cylinder at a time with side 0 first, in the order of their numbers. Some
  end after the last block in use: the rest is read as `&E5`, a formatted disk's filler.
- **`load_cpm_disk`** is what a drive takes: those images, every format in `disk_formats.h`, or one `.COM` program,
  which it puts on a formatted disk (`cpm_disk_with_file`) so that it can be started from drive B.
- **`write_cpm_disk`** saves a disk that the machine wrote to as a plain image if its sectors alone hold all of it, and
  otherwise as an Extended DSK. An Extended DSK has no single density here, so an Osborne's single-density disk with
  anything out of the ordinary on it is kept in savestates only, and the user is told.

Vitrine's own. Tests: `tests/cpm_disk_tests.cpp` (synthetic disks).
