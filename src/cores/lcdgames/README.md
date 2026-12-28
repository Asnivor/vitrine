<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Pocket games with a liquid crystal display

The core `gamewatch`: Nintendo's Game & Watch, the Micro Vs. System and the Bassmate Computer. What it does, how it was checked and
what is open is in [`docs/gamewatch.md`](../../../docs/gamewatch.md).

| File | Contents |
|---|---|
| `lcdgames.h/.cpp` | The machine round the processor, which is the same for every such game, and the factory over a table of games |
| `games.h` | What a table says about a game: chip, files, displays, buttons |
| `nintendo_games.cpp` | Nintendo's table |
| `sm510_debug.h` | The debugger's services over the processor |
| `tests/` | `[gamewatch]` with the games' own programs, which are local |

The processor is `src/devices/cpu/sm510/`, the display `src/devices/video/lcd_glass/`.
