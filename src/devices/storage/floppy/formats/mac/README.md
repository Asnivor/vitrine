<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Macintosh disk images

| Format | Read | Written back |
|---|---|---|
| DiskCopy 4.2 (`.dc42`, `.image`), 400K to 1.44 MB, with or without tags | yes | yes, with its name and new checksums |
| Raw sectors (`.dsk`, `.img`): 409,600, 819,200, 737,280 or 1,474,560 bytes | yes | yes |
| MOOF (`.moof`), bitstream and flux tracks | yes | yes, as bitstream tracks |
| A2R (`.a2r`), 3.5-inch disks in GCR | yes | as a MOOF |

A sector image is laid out as the Macintosh's own driver formats it: 6-and-2 GCR, self-sync groups, address and data
marks, 2:1 interleave, 12 to 8 sectors a track by zone. Written disks are read back from their cells the way the
driver reads them. If a sector can't be found, a sector image could not hold the disk, so it is saved as a MOOF
rather than losing anything.

A MOOF's checksum is checked. Its flux tracks are turned into cells of about 2 microseconds as they are loaded.

An A2R has several readings of each track, each longer than a revolution. The revolution is cut where the cells come
round to the first ones, and the first reading in which every sector is good is taken, or the best there is.

The 720K and 1.44 MB sizes are MFM, with 9 and 18 sectors to a track as IBM's: they are refused unless the caller has a
SuperDrive (`superdrive`).

The parts that the first Lisa's disks share (the header's and data field's codes, reading a track's sectors, DiskCopy's
wrapping) are functions of their own, which [`twiggy`](../twiggy/README.md) uses.

## Origin

MAME `src/lib/formats/ap_dsk35.cpp` (sector layout, GCR, DiskCopy), `as_dsk.cpp` (MOOF) and `flopimg.cpp`
(Olivier Galibert, R. Belmont, BSD-3-Clause). The MOOF format is John K. Morris's, from its published reference.

## Not modelled

- The Apple II's layout, and an A2R of an MFM disk.
- NDIF and UDIF images (DiskCopy 6).

## Tests

`tests/mac_disk_tests.cpp`, tag `[mac-disk]`.
