<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# PC floppy formats

`pc_formats.h` reads the disks of the IBM PC and its compatibles, and writes the plain ones back.

| Format | What it is |
|---|---|
| IMG, IMA, DSK, 360, VFD | Sectors one after the other. The shape comes from the boot sector's parameter block when it is sound, else from the size: 160K, 180K, 320K, 360K, 400K, 640K, 720K, 800K, 1.2M, 1.44M, 1.6M, 1.68M, 1.72M and 2.88M. |
| FLP | The same sectors after a header of 13 bytes ("PCM", then sides, tracks, sectors and sector size), as TOSEC has the RM Nimbus's disks. Written back without the header. |
| IMD | Dave Dunfield's ImageDisk: each track's sectors with their numbers, deleted marks and errors, in FM or MFM. |
| MFM | HxC's raw cells of each track, which MAME's software lists use for copy-protected disks. |

TD0, HFE, SCP, IPF, KryoFlux and the rest go to their own readers through `load_disk_image()`.

Tracks are drawn out to a whole turn at their density: 250 kbit/s at 300 rpm, 500 kbit/s at 360 rpm (1.2M) and at 300
(1.44M), 1 Mbit/s at 300 rpm (2.88M).

`fat12_disk.h` makes a 720K MS-DOS disk from files, for a machine that reads such disks but whose programs are often kept
as files alone (the Enterprise).

IMD is read by `../imd/` and MFM by `../hfe/`; this folder gives an IMD's tracks the length of a turn. Written for
Vitrine; nothing is ported.
