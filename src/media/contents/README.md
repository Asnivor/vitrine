<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Files that are no disk, tape or CD

What is in an archive, a cartridge, a snapshot, a program or a piece of music: its parts as files, and what it says of
itself (its title, its author, where it starts).

| File | What it is |
|---|---|
| `contents.*` | the way in, and what comes back |
| `parts.*` | what the readers below share |
| `archives.cpp` | zip, 7z, LHA and the others, and WHDLoad packs |
| `cartridges.cpp` | cartridge files with a heading |
| `roms.*` | ROMs without one, told by what their machine looks for in them |
| `snapshots.cpp` | snapshots of whole machines |
| `programs.cpp` | programs that are loaded straight into memory |
| `music.cpp` | music files |

Tests: `archive_tests.cpp`, `cartridge_tests.cpp`, `rom_tests.cpp`, `snapshot_tests.cpp`, `program_tests.cpp` and
`music_tests.cpp` in `tests/unit/media`.
