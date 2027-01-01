<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Changing disks and tapes

Files and folders added, deleted and renamed on an image that is open. A changed image is read back before it is
given, and every file on it has to be as it should.

| File | What it is |
|---|---|
| `edit.*` | disks. A large image keeps its changed blocks beside it |
| `recorded_sectors.*` | images that record a disk track by track, whose sectors can be written where they are: D88, DMK, JV3, MFM_DISK, IMD and FDI |
| `tape_edit.*` | tapes, cut into blocks that are kept byte for byte |
| `transfer.*` | files copied from one open medium to another, and a trial that says beforehand what each would lose |
| `carry.*` | a file's type, load address, start line and date in another system's words |

Tests: the `*_edit_tests.cpp`, `edit_steps_tests.cpp` and `transfer_tests.cpp` in `tests/unit/media`.
