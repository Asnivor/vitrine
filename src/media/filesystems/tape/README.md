<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Files on tapes

What is on a tape, as files. A machine's ROM saves a file as a header and its data, in one block or many, and those
are put together here. What has no header is listed as a block. A tape is read in order, so a second file of the same
name is a file of its own.

| File | What it is |
|---|---|
| `tape_files.cpp` | the tapes of the larger systems, and the way in |
| `machine_tapes.cpp` | tape and program files of machines with a format of their own |
| `hp80_tape.cpp` | the HP-85's cartridges (HTI), found by their directory |
| `small_tapes.cpp` | .cas, .tap and .k7 files, told apart by the marks of the ROM that wrote them |
| `tape_signal.*` | bytes found in the pulses of a sound recording |
| `tape_list.h` | the list of files that the readers fill |

The layouts are those that the cores' tape readers play, checked against the TOSEC collections.
[`docs/media-library.md`](../../../../docs/media-library.md) has the counts. Tests: `machine_tapes_tests.cpp` and
`small_tape_tests.cpp` in `tests/unit/media`.
