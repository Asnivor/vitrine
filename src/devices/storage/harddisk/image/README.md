<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# A hard disk's image

`HardDiskImage` holds a hard disk's file as it was put in, and beside it the 256-byte pieces the machine has written. A save
state holds only those pieces, and `contents()` gives the whole file for writing back. It is a `ScsiMedium`, so any SCSI disk
can use it, and the X68000's SASI port reads its 256-byte blocks from it.

Used by the X68000 and the Atari ST. Ours; not ported.
