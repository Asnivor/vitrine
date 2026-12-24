<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# National JR-100

Matsushita's JR-100 (1981) and its export version, the JR-100U. How it works, what runs and what is open:
[`docs/jr100.md`](../../../docs/jr100.md).

| File | What it is |
|---|---|
| `jr100.cpp` | The machine: memory, picture, speaker, joystick, and the core's factory |
| `keyboard.cpp` | The 45 keys and their places in the matrix |
| `tape_loader.cpp` | The ROM's tape routines run on the tape's edges, for loading in a hurry |

The processor is `devices/cpu/m6801` as the MB8861, the 6522 `devices/io/via6522` and the `.prg` files
`devices/storage/tape/formats/jr100_prg`.

## Where it comes from

Written for Vitrine from Enri's circuit diagrams and notes on the JR-100 (cmpslv3.stars.ne.jp), from what the ROM does
when it is run, and from facts in MAME's driver (`src/mame/matsushita/jr100.cpp`, BSD-3-Clause).

## Tests

`tests/jr100_tests.cpp`; those marked `[local]` need the ROMs, and some the games, of `tests/data/local`.
