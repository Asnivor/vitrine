<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Twiggy disk images

The first Lisa's 5.25" disks: 1702 sectors of 512 bytes, each with 12 tag bytes, 851 a side on 46 tracks of 22 down to 15
sectors.

| Format | Read | Written back |
|---|---|---|
| DiskCopy 4.2 (`.dc42`, `.image`): 871,424 bytes of data and 20,424 of tags, side 0 and then side 1, each from track 0 | yes | yes, with its name and new checksums |

A track is laid out as the controller's own program (341-0138) formats it: sync, a run of A9 before the first sector (the
program times a revolution by it), headers `D5 AA 96` with track, sector, side, format and checksum, and the
Macintosh's data field. The sectors go round in two halves (0, 11, 1, 12...). The track beyond side 0's last and before
side 1's first, which only the measuring of the speed uses, is not in an image and is made up with empty sectors.

A sector that can't be read back is written as an empty one. An image without tags is refused: the boot ROM and the
systems need them.

## Origin

Vitrine's own code, from the controller's program. The GCR is that of [`mac`](../mac/README.md).

## Tests

`tests/twiggy_image_tests.cpp`, tag `[twiggy]`.
