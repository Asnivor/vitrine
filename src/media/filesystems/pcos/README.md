<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PCOS (Olivetti M20)

PCOS, the Olivetti M20's own system. A disk is sectors of 256 bytes, sixteen to a track. The track that starts with
sector 0x200 has the volume's name and its map of free sectors, then fourteen sectors of the directory: a file's entry
is its name of up to 14 letters and the number of its first sector, which says how long the file is and which runs of
sectors it has. The files' own numbers leave the directory's track out. The disk's first track is single density, with
half as much in a sector, so an image that describes its tracks may have 2K less before the rest. Worked out from 35
disks.

Files can be read, but not changed. The disk can be checked for damage (`media/check`). Tests: `pcos_check_tests.cpp`,
`pcos_damage_tests.cpp` in `tests/unit/media`.
