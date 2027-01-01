<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The games on the TMS1000

A table for each game: its files, what the chip's pins are wired to, its lights and buttons, and the case drawn round
it. `games.h` explains the fields.

| File | What it is |
|---|---|
| `games.h` | what a game's table says |
| `board_games.cpp` | games with a board, cards or a friend beside them: Dark Tower, Stop Thief, Code Name: Sector |
| `coleco_games.cpp` | Coleco's Head to Head games and Total Control 4 |
| `entex_games.cpp` | Entex's sports, Space Invader and Raise the Devil |
| `learning_games.cpp` | calculators that ask the questions, such as Little Professor, and Ditto |
| `lighted_games.cpp` | rows of lamps: Computerized Arcade, XL 25, Quiz Wiz Challenger |
| `logic_games.cpp` | Comp IV and Amaze-A-Tron |
| `memory_games.cpp` | tunes to repeat, such as Simon, and Merlin |
| `pastime_games.cpp` | quick hands, pinball and the stars: Electronic Master Mind, Astro, Zodiac |
| `sports_games.cpp` | football, pool (Bank Shot) and Split Second |
| `team_games.cpp` | team sports by Coleco, Conic, Entex, Fonas, Tiger, Tomy and U.S. Games |

How the games are wired comes from MAME's `hh_tms1k.cpp` (BSD-3-Clause), and where the lights and the print lie from
its layouts (CC0-1.0); each file names them. The cases are drawn for Vitrine. Tests are in `../tests`.
