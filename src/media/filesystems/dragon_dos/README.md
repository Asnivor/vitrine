<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# DragonDOS and SuperDOS

DragonDOS, the Dragon's own, and SuperDOS after it. Sectors of 256 bytes, 18 a track, counted from the disk's start; a
disk of two sides has 36 to its track, one side's after the other's. Track 20 is the directory and track 16 a copy of
it. Its first two sectors are a map with a bit for each sector, set for a free one, the lowest bit first; the first
ends with the tracks and the sectors of a track, and those two inverted, which is the mark this goes by. The layout of
an entry is at the head of `dragon_dos.cpp`.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`dragon_dos_damage_tests.cpp` in `tests/unit/media`.
