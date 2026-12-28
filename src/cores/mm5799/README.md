<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Electronic games on National's MM5799

Mattel's Basketball, Soccer and Hockey, the QuizKid Racer and Speller, and Sinclair's Cambridge Programmable. What it does,
how it was checked and what is open is in [`docs/mm5799.md`](../../../docs/mm5799.md).

| File | Contents |
|---|---|
| `mm5799.h/.cpp` | The machine around the processor, and the factory |
| `mm5799_debug.h` | The debugger's services |
| `games.h` | What a game's table says: its files, what its pins drive and what they read |
| `games/` | The tables, with the lights, the buttons and the case |
| `tests/` | `[mm5799]` with the games' own programs, which are local |

The processor is `src/devices/cpu/mm5799/`, and what every game with lights has in common is `src/cores/handhelds/`.
