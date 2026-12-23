<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# A hard disk in a CHD

`ChdDisk` reads a hard disk from MAME's compressed format, a hunk at a time as it is wanted, so that a disk of many
gigabytes needn't fit in memory. The file's bytes come from whoever opens it. It only reads: libchdr, which does the
decompression, can't write, and neither can a CHD that keeps only its differences from another be opened without that one.

A CHD of a CD is `storage/optical/cd_image/`'s. Used by the media tool. Ours; not ported.
