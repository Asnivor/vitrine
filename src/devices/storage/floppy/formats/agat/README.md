<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Agat 840K disks

A disk of 80 cylinders, two sides and 21 sectors of 256 bytes a track, kept as each track's bytes with a mark beside those
that are sync bytes. That is all the machine's controller can tell apart.

| File | Size | Contents |
|---|---|---|
| `.dsk` | 860160 | The sectors, track by track, side 0 before side 1. Some have a comment of up to 256 bytes after them, others an emulator's 256-byte header before; both are kept when the disk is written back |
| `.aim` | 2068480 | 6464 words a track: a byte, and what it is (data, sync, index, the track's end). It can hold any format |
| `.nib`, `.im` | 947520 | 21 sectors of 282 bytes a track, without marks. The tracks are made again in the standard layout, with a protected disk's long field and the bytes after its sectors |

A standard track has 13 bytes of gap, then for each sector `A4`, sync, `95 6A`, volume, track, sector, `5A`, a gap, `A4`,
sync, `6A 95`, the data, a checksum with the carries added back, `5A` and a gap.

A written disk goes back to the kind of file it came from if that was a `.dsk` and all its sectors can still be read;
otherwise it becomes an `.aim`.

The layout is the controller's manual's (agatcomp.ru); the AIM file is as MAME's `aim_dsk.cpp` (BSD-3-Clause) reads it. No
code was taken. Tests: `[agat_disk]`.
