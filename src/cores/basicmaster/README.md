<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hitachi Basic Master Jr

The MB-6885 (1982). How it works, what runs and what is open: [`docs/basicmaster.md`](../../../docs/basicmaster.md).

| File | What it is |
|---|---|
| `basicmaster.cpp` | The machine: memory and its switches, picture, colour adapter, sound, timer, and the core's factory |
| `keyboard.cpp` | The keys and their places in the matrix |
| `tape_input.cpp` | The cassette's demodulator, and bytes taken from the tape at once for loading in a hurry |

The processor is `devices/cpu/m6801` as the MC6800, the sound `devices/sound/dac` and the `.bin` and `.s` files
`devices/storage/tape/formats/bmjr_tape`.

## Where it comes from

Written for Vitrine from Enri's notes and circuit diagrams (cmpslv3.stars.ne.jp), from what the ROMs do when they are run,
and from facts in MAME's driver (`src/mame/hitachi/bmjr.cpp`, BSD-3-Clause).

## Tests

`tests/basicmaster_tests.cpp`; those marked `[local]` need the ROMs, and some the games, of `tests/data/local`.
