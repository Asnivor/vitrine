<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Pocket games with a liquid crystal display

Three cores of one machine. `gamewatch`: Nintendo's Game & Watch, the Micro Vs. System and the Bassmate Computer
([`docs/gamewatch.md`](../../../docs/gamewatch.md)). `lcdgames`: Konami's, Tiger's, Elektronika's, Tronica's and VTech's games
([`docs/lcdgames.md`](../../../docs/lcdgames.md)). `rzone`: the cartridges of Tiger's
R-Zone ([`docs/rzone.md`](../../../docs/rzone.md)). The documents say how it works, how it was checked and what is open.

| File | Contents |
|---|---|
| `lcdgames.h/.cpp` | The machine round the processor, which is the same for every such game, and the factory over a table of games |
| `games.h` | What a table says about a game: chip, files, displays, buttons |
| `nintendo_games.cpp`, `other_games.cpp`, `rzone_games.cpp` | Nintendo's table, the other makers', and the R-Zone's |
| `sm510_debug.h` | The debugger's services over the processor |
| `tests/` | `[gamewatch]`, `[lcdgames]` and `[rzone]` with the games' own programs, which are local |

The processor is `src/devices/cpu/sm510/`, the display `src/devices/video/lcd_glass/`.
