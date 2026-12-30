<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# FD-5 disks

The disks of the FD-5, Sord's floppy disk unit for the M5: 40 tracks of 16 sectors of 256 bytes on one side. `fd5_dos.h`
says how a disk is laid out, and reads its directory and the map of its blocks from anything that can give it a block.

Worked out from the unit's ROM (its GEN command lays an empty disk down) and from the disk that Sord delivered with it, "M5
Init Program Rev.00A". Used by the disk window (`src/devices/storage/floppy/analysis`), by the media tool
(`src/media/filesystems/fd5_dos`) and to recognise the files.
