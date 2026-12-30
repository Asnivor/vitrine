# PK-01 Lviv

The Soviet Ukrainian home computer of 1986, in its production and prototype versions. What it does, how it was checked
and what is open is in [`docs/lviv.md`](../../../docs/lviv.md).

| File | Contents |
|---|---|
| `lviv.h/.cpp` | The machine: memory, ports, waits, picture, sound, media, settings and the factory |
| `keyboard.h/.cpp` | The keyboard's twelve lines, its rows and Latin and Cyrillic legends |
| `lvt.h/.cpp` | `.lvt` and `.lvr` recordings, a program's parts as one tape, and the signal BASIC writes for them |
| `tests/` | `[lviv]`; most need the firmware |

The wiring follows MAME's Lviv driver (BSD-3-Clause); the CPU's clock and its waits are Emu80's measurements
(GPL-3.0-or-later). No code was taken from either.
