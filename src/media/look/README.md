<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# A closer look

For the media tool's pages that show a disk or a file as it is.

| File | What it is |
|---|---|
| `byte_search.*` | looks for text, in the machines' own letters too, or for bytes written in hex, with ?? for any |
| `compare.*` | two disks or files: what they share and where they differ |
| `disk_map.*` | the tracks of a disk and the sectors on each |
| `disk_picture.*` | a side of a disk drawn round |

Tests: `look_tests.cpp` in `tests/unit/media`.
