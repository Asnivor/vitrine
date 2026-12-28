<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Fluorescent tabletop games

Fifty-five games of 1979 to 1984 whose display is a drawing. What the core does, how it was checked and what is open is in
[`docs/vfdgames.md`](../../../docs/vfdgames.md).

| File | Contents |
|---|---|
| `vfdgames.h/.cpp` | The machine around the processor, its firmware and the factory |
| `hmcs40_games.cpp`, `ucom4_games.cpp`, `melps4_games.cpp` | A table for each game: its chip and files, and what hangs on which pin |
| `pair_match.*` | Pair Match's second processor, and its display, of which there is no drawing |
| `cop_sound.h` | The COP411 that makes the sounds of Entex's Turtles and Stargate |
| `pins.*` | How the tables name pins, and the wiring from the processor's outputs to grids and plates |
| `vfd_meter.h` | How bright each piece of the display is |
| `debug.h` | The debugger's services over an HMCS40 |

The processors are `src/devices/cpu/hmcs40/`, `src/devices/cpu/ucom4/` and `src/devices/cpu/melps4/`.
