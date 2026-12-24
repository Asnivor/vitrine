<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# PEL Orao

The Orao 102 and 103 of PEL, Varaždin. How they work, what runs and what is open:
[`docs/orao.md`](../../../docs/orao.md).

| File | What it is |
|---|---|
| `orao.cpp` | The machine: memory, picture, speaker, cassette, and the core's factory |
| `keyboard.cpp` | The keys as they are on the machine, and their contacts |

The tapes are `devices/storage/tape/formats/orao_tap`.

## Where it comes from

Written for Vitrine from what the ROMs do, the machine's manual, Rama's photographs of an Orao (Wikimedia Commons), and
facts in MAME's driver (`src/mame/sfrj/orao.cpp`, BSD-3-Clause, Miodrag Milanovic).

## Tests

`tests/orao_tests.cpp`, which need the ROMs of `tests/data/local`, and the test ROM in `tests/roms/orao`.
