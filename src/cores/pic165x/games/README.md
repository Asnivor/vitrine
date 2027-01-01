<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The games on the PIC1650 and PIC1655

A table for each game: its files, what the chip's pins are wired to, its lights and buttons, and the case drawn round
it. `../games.h` explains the fields.

| File | What it is |
|---|---|
| `games.cpp` | all of them in one list |
| `sport_games.cpp` | basketball, football and Rocket Pinball |
| `toy_games.cpp` | toys: Touch Me, Maniac, Flash, Le Boom and others |

How the games are wired comes from MAME's `hh_pic16.cpp` (BSD-3-Clause), and where the lights and the print lie from
its layouts (CC0-1.0); each file names them. The cases are drawn for Vitrine. Tests are in `../tests`.
