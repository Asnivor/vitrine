# CP/M machines' disks

`cpm_disks.{h,cpp}`: how the disks of the Osborne, the Kaypro and the Epson QX-10 are laid out, the plain images of
their sectors, and the filing system's shape on them. The cores and the media tool share it.

| Format | Tracks | Sectors | Before the directory | Blocks |
|---|---|---|---|---|
| Osborne, double density | 40, one side | 5 of 1024, from 1 | 3 tracks | 1K |
| Osborne, single density (FM) | 40, one side | 10 of 256, from 1; files skip every other sector | 3 tracks | 2K |
| Kaypro II | 40, one side | 10 of 512, from 0 | 1 track | 1K |
| Kaypro 4 and 10 | 40, two sides | 10 of 512, from 0 on side 0 and 10 on side 1, whose IDs also say side 0 | 1 track | 2K |
| Epson QX-10 | 40, two sides | 10 of 512, from 1; the first two cylinders have 16 of 256 | 2 cylinders | 2K |

- **Where it was read from**: the machines' own system disks (ImageDisk images of Osborne's CP/M 2.2, Kaypro's CP/M 2.2F
  and 2.2G, and Epson's CP/M 2.2 of 1983). The sectors' order round the track is those disks'.
- **Each format names its machines** (`machines`, between spaces), and a core and `media/registry` look only among
  their own. A new machine's row changes nothing for the others there. `read_cpm_disk` and the media tool look through all
  of them, and the first whose directory fits is taken.
- **A plain image** has the sectors alone, a cylinder at a time with side 0 first, in the order of their numbers. Some
  end after the last block in use: the rest is read as `&E5`, a formatted disk's filler.
- **`load_cpm_disk`** is what a drive takes: those images, every format in `disk_formats.h`, or one `.COM` program,
  which it puts on a formatted disk (`cpm_disk_with_file`) so that it can be started from drive B.
- **`write_cpm_disk`** saves a disk that the machine wrote to as a plain image if its sectors alone hold all of it, and
  otherwise as an Extended DSK. An Extended DSK has no single density here, so an Osborne's single-density disk with
  anything out of the ordinary on it is kept in savestates only, and the user is told.

Vitrine's own. Tests: `tests/cpm_disk_tests.cpp` (synthetic disks).
