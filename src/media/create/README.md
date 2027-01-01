<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# New media

Disks formatted as their machine formats them, with nothing on them, and empty tapes.

| File | What it is |
|---|---|
| `blank.*` | floppy disks and tapes |
| `hard_disk.*` | hard disks divided into partitions and formatted, and a partition formatted anew. Only the parts that hold something are given |

Tests: `hard_disk_tests.cpp` and others in `tests/unit/media`.
