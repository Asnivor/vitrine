<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Programs

Files that hold a program and where it goes in memory, without a disk or a tape. Each reader only says what is in the file: the
core puts it into memory, and the media library shows it (`src/media/contents/programs.cpp`).

| Folder | Files | Where it came from |
|---|---|---|
| `vz/` | the VTech Laser's and VZ's `.vz` | MAME `vtech1.cpp` (GPL-2.0-or-later); was in the core |

The tests are the core's own and `tests/unit/media/snapshot_tests.cpp`.
