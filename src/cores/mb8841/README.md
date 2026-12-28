<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Scrabble Lexor

Selchow & Righter's computer word game on Fujitsu's MB8841. What it does, how it was checked and what is open is in
[`docs/mb8841.md`](../../../docs/mb8841.md).

| File | Contents |
|---|---|
| `mb8841.h/.cpp` | The machine around the processor, and the factory |
| `games.h`, `games.cpp` | The table with the display, the keys and the case |
| `tests/` | `[mb8841]` with the game's own program, which is local |

The processor is `src/devices/cpu/mb88xx/`, and what every game with lights has in common is `src/cores/handhelds/`.
