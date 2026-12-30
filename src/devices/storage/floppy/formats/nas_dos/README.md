<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NAS-DOS disks

The disks of NAS-DOS, which Lucas Logic sold in ROM for the Nascom 2's floppy disk controller: 80 tracks of 16 sectors of
256 bytes, on one side or two. `nas_dos.h` says how a disk is laid out, whether an image is one, and what a file's 16 bytes
in the directory mean.

Images are the sectors one after another (`.dsk`), of 327,680 or 655,360 bytes. Their size is as MAME's `nascom_dsk.cpp`
has it; the rest was worked out from the NAS-DOS ROM and six disks in MAME's software list. Used by `src/cores/nascom`, by
`src/media/filesystems/nas_dos` and to recognise the files.
