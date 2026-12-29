<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Mattel's games on the B6000 and B6100

Football, Auto Race, Missile Attack, Baseball and Gravity. What it does, how it was checked and what is open is in
[`docs/b6000.md`](../../../docs/b6000.md).

| File | Contents |
|---|---|
| `b6000.h/.cpp` | The machine around the processor and the factory |
| `b6000_debug.h` | The debugger's services over the processor |
| `games.h/.cpp` | A table for each game: its chip, how it is wired, its lights and buttons, and its case |
| `tests/` | `[b6000]` with the games' own programs, which are local |

The processor is `src/devices/cpu/b6000/`, and what every game with lights has in common is `src/cores/handhelds/`.
