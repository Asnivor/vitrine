<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Vitrine as a program

What concerns the desktop rather than a machine.

| File | What it is |
|---|---|
| `file_associations.*` | which kinds of file the desktop opens with vitrine-media, for this user only, and each put back as it was |
| `single_instance.*` | one running copy for each folder: a second one hands its files to the first |

Tests: `program_tests.cpp` in `tests/unit/host`.
