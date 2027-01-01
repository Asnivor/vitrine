<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Acorn DFS (BBC Micro, Electron, Atom)

Acorn's Disc Filing System, one side of a BBC Micro's, Electron's or Atom's disk: sectors of 256 bytes, the first two
the catalogue of up to 31 files, each in one piece. From Acorn's Disc Filing System User Guide. Watford Electronics'
DFS takes 62: sectors 2 and 3 are a second catalogue, with eight bytes of AA where the title would be.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`acorn_dfs_damage_tests.cpp` in `tests/unit/media`.
