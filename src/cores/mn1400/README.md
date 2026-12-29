<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Electronic games on Matsushita's MN1400

Lakeside's Computer Perfection and Tomy's Basketball. What they do, how they were checked and what is open is in
[`docs/mn1400.md`](../../../docs/mn1400.md).

| File | Contents |
|---|---|
| `mn1400.h/.cpp` | The machine around the processor, and the factory |
| `games.h` | What a game's table says: its file, what its pins drive and what they read |
| `games.cpp` | The tables, with the lights, the buttons and the case |
| `tests/` | `[mn1400]` with the games' own programs, which are local |

The processor is `src/devices/cpu/mn1400/`, and what every game with lights has in common is `src/cores/handhelds/`.
