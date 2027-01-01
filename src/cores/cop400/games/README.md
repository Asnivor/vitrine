<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The games on the COP400

A table for each game: its files, what the chip's pins are wired to, its lights and buttons, and the case drawn round
it. `../games.h` explains the fields.

| File | What it is |
|---|---|
| `games.cpp` | all of them in one list |
| `sport_games.cpp` | the sports: Mattel's, and Coleco's later Head to Head games |
| `toy_games.cpp` | toys and board games: Einstein, Lightfight, Electronic Battleship, Funtronics |
| `desk_games.cpp` | a board game's banker (Dalla$), a programmer's aid and two calculators |
| `later_games.cpp` | games that first came with another chip |

How the games are wired comes from MAME's `hh_cop400.cpp` (BSD-3-Clause), and where the lights and the print lie from
its layouts (CC0-1.0); each file names them. The cases are drawn for Vitrine. Tests are in `../tests`.
