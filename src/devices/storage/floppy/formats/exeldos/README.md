<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ExelDOS disks

The disks of ExelDOS, for Exelvision's Exeldisk: 80 tracks of 16 sectors of 256 bytes, on two sides or one. `exeldos.h` says
how the space, the catalogue and the files are kept, whether an image is such a disk, and reads its files.

Raw images are the sectors one after another, both sides of a track together (`.fd`, 655,360 bytes, or 327,680 for one side).
`exeldos_sectors()` gets the same from a dump such as Teledisk's.

The layout is from the ExelDOS manual (Exelvision, chapter XVII, "Spécifications techniques") and was checked on 14 disks. Used
by `src/cores/exl100`, by `src/media/filesystems/exeldos`, and to recognise and start the disks.
