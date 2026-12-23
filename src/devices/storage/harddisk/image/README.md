<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# A hard disk's image

`HardDiskImage` holds a hard disk's file as it was put in, and beside it the 256-byte pieces the machine has written. A save
state holds only those pieces, and `contents()` gives the whole file for writing back. It is a `ScsiMedium`, so any SCSI disk
can use it, and the X68000's SASI port reads its 256-byte blocks from it.

Used by the X68000 and the Atari ST.

`ImageStore` is for larger ones: the bytes in memory or read from the file as they are needed, and the 4 KB pages the machine
has written. It knows nothing of blocks or headers, so a core puts its own shape round it. Used by the PC-98 and the FM
Towns.

Ours; not ported.
