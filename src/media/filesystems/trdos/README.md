<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TR-DOS (Beta 128)

TR-DOS, the Beta 128's: sectors of 256 bytes, 16 to a track; the first track has a catalogue of 128 files, each in one
piece, and a sector about the disk.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`trdos_damage_tests.cpp` in `tests/unit/media`.
