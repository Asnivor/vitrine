<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Checking disks

Whether the files on a disk are kept as they should be, and what can be done about it when they aren't.

| File | What it is |
|---|---|
| `check.*` | reads every file and follows every list and map. Checking changes nothing |
| `faults.*` | what was found, in words for the user. With a disk to repair, a filing system puts right what it can as it goes |

The filing systems do the looking, each in its own folder under `media/filesystems`. Tests: `check_tests.cpp` and the
`*_damage_tests.cpp` in `tests/unit/media`.
