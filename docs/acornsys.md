<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Acorn System 1 to 5

Core `acornsys`. Acorn's first products: 6502 machines made of Eurocards.

## Machines

| Model | Year | Screen | Memory | Storage | In ROM |
|---|---|---|---|---|---|
| System 1 (`system1`) | 1979 | eight digits | 1K | tape | the monitor, 512 bytes |
| System 2 (`system2`) | 1980 | 40-column teletext card | 1K and an 8K card | tape | COS |
| System 3 (`system3`) | 1980 | 40-column teletext card | 1K and 16K | 8271 disks, tape | DOS |
| System 4 (`system4`) | 1981 | 40-column teletext card | as the System 3 | two drives, tape | DOS |
| System 5 (`system5`) | 1982 | 80-column card | 2 MHz, memory to &DFFF | two drives, tape | DOS 5 |

The System 1 has no screen, so its picture is its own front: the keypad and the display, whose digits glow for as long
as the program lights them.

## Settings

- `model`.
- `memory`: the model's own, or 48K for the Systems 2 to 4. BBC BASIC from disk needs that.
- `socket`: where a ROM file goes (&A000 to &D000). BASIC's place is &C000.
- Cosmetic: `screen` (colour or a green monitor), `brightness` of the System 1's digits.

## Media, and what to type

| Slot | Files |
|---|---|
| Drives 0 and 1 | SSD, and DSK with the same contents |
| Tape | UEF, CSW, WAV |
| ROM | a raw image, for `socket` |

- **A disk:** `CAT` lists it; a program's name runs it. `FPBASIC` starts the floating-point BASIC of the Utilities disk.
- **A tape, System 2 and later:** `RUN ""` for whatever comes, or `LOAD "NAME"`; it asks for the tape to be played and waits for a key. Press Play, then a key.
- **A tape, System 1:** `L`, then play the tape.

## Not there

Econet, the printer's card, the Teletext and laboratory cards, and the 6809 processor card.

## Tests

`[acornsys]`, with the ROMs in `tests/data/local/firmware/acornsys`, and `[ins8154]`.

`tests/roms/acornsys` has test ROMs of our own: `system1.asm`, `acornsys.asm` for the Systems 2 to 4 and `system5.asm`.

## Open items

In the issue tracker, under [`core: acornsys`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+acornsys%22).
