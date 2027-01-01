<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Opening a file

From a file to what is on it: its format (`media/registry`), its sectors, its partitions, and the filing system of
each. Opening changes nothing.

| File | What it is |
|---|---|
| `medium.*` | `Medium` and its volumes |
| `odd_disks.*` | disk formats that one or two machines have to themselves |
| `recorded.h` | a disk as its image recorded it, track by track |

Tests: `media_tests.cpp` and `odd_disk_tests.cpp` in `tests/unit/media`.
