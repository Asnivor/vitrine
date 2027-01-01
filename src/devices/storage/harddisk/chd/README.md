<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# A hard disk in a CHD

`ChdDisk` reads a hard disk from MAME's compressed format, a hunk at a time as it is wanted, so that a disk of many
gigabytes needn't fit in memory. The file's bytes come from whoever opens it. libchdr does the
decompression. A CHD that keeps only its differences from another can't be opened without that one.

`write_chd` writes one, a hunk at a time as well: compressed with zlib, or as it is, which is the kind that MAME can write
to. libchdr can't write; this follows the format as MAME's `chd.cpp` has it.

A CHD of a CD is `storage/optical/cd_image/`'s. Used by the media tool. Ours; not ported.
