<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# National JR-200

Matsushita's colour home computer of 1982 and its export model, the Panasonic JR-200U. How it works, what runs and what
is open: [`docs/jr200.md`](../../../docs/jr200.md).

| File | What it is |
|---|---|
| `jr200.cpp` | The machine: memory, picture, sound, the lines between the chips, and the core's factory |
| `keyboard.cpp` | The keys and what each sends in every mode |
| `keyboard_processor.cpp` | The MN1544 by what it does: the character set, keys, sticks and the click |
| `tape_loader.cpp` | The ROM's routine that reads a byte, for hurried tapes |

The processor is `devices/cpu/m6801` as a 6800, the I/O chip `devices/io/mn1271`, and the `.cjr` files
`devices/storage/tape/formats/cjr`.

## Where it comes from

Written for Vitrine from Enri's circuit diagrams and notes (cmpslv3.stars.ne.jp), the JR-200U's manual, the
measurements at kameli.net/marq, what the ROMs do when they are run, and facts in MAME's driver
(`src/mame/matsushita/jr200.cpp`).

## Tests

`tests/jr200_tests.cpp`; all need the ROMs, and some the games, of `tests/data/local`.
