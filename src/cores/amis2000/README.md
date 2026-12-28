<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Wildfire

Parker Brothers' electronic pinball on AMI's S2150. What it does, how it was checked and what is open is in
[`docs/amis2000.md`](../../../docs/amis2000.md).

| File | Contents |
|---|---|
| `amis2000.h/.cpp` | The machine around the processor, its sound, and the factory |
| `games.h`, `games.cpp` | The table with the lights, the buttons and the case |
| `tests/` | `[amis2000]` with the game's own program, which is local |

The processor is `src/devices/cpu/amis2000/`, and what every game with lights has in common is `src/cores/handhelds/`.
