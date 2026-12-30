<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Electronic games on NEC's uCOM-4

Game Robot 9 (Fabulous Fred), Tactix, Name That Tune, Break Free and Epoch's Electronic Football. What it does, how it was checked and
what is open is in [`docs/ucom4.md`](../../../docs/ucom4.md).

| File | Contents |
|---|---|
| `ucom4.h/.cpp` | The machine around the processor and the factory |
| `games.h/.cpp` | A table for each game: its chip, how it is wired, its lights and buttons, and its case |
| `tests/` | `[ucom4]` with the games' own programs, which are local |

The processor is `src/devices/cpu/ucom4/`, and what every game with lights has in common is `src/cores/handhelds/`.
