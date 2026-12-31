<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Multitech MPF-II and Microdigital TK2000

How they work, what runs and what is open: [`docs/mpf2.md`](../../../docs/mpf2.md).

| File | What it is |
|---|---|
| `mpf2.cpp` | The machine: memory, switches, speaker, two cassettes, printer, and the core's factory |
| `printer.h` | The printer connector, and Multitech's dot printer on it |
| `keyboard.cpp` | Both keyboards as they are on the machines, and their contacts |

The picture is `cores/apple2/video.h`, the disk card's drives are `cores/apple3/disk_drives.*`, and the tapes are
`devices/storage/tape/formats/ct2_tape`.

## Where it comes from

Written for Vitrine from Microdigital's technical manual, Multitech's user's manual, the ROMs, a photograph of a TK 2000 II
(Wikimedia Commons), and facts in MAME's driver (`src/mame/apple/tk2000.cpp`, BSD-3-Clause, R. Belmont, M. Capdeville).

## Tests

`tests/mpf2_tests.cpp`, which need the ROMs and software of `tests/data/local`, and the test ROM in `tests/roms/mpf2`.
