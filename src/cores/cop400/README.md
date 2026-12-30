<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Electronic games on National's COP400

Mattel's Basketball 2, Soccer 2, Look Alive! Football and Funtronics, Coleco's later Head to Head games, Lightfight, Electronic
Battleship, the later Space Invader and others. What it does, how it was checked and what is open is in [`docs/cop400.md`](../../../docs/cop400.md).

| File | Contents |
|---|---|
| `cop400.h/.cpp` | The machine around one or two processors, what moves in some of the games, and the factory |
| `games.h` | What a game's table says: its chip, what its pins drive and what they read |
| `games/` | The tables, with the lights, the buttons and the case |
| `tests/` | `[cop400]` with the games' own programs, which are local |

The processor is `src/devices/cpu/cop400/`, and what every game with lights has in common is `src/cores/handhelds/`.
