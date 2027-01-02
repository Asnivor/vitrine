<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The game shelf

Games in the user's folders: what each is for, and starting it.

| File | What it is |
|---|---|
| `game_shelf.*` | the games, with the sides and disks that belong together, and what the user settled for each |
| `last_played.*` | what was played last, for the start screen's "Continue" |
| `recognise.*` | which machine a file is for, by its contents, its extension, its folders' names and the tags in its own |
| `start_game.*` | the machine and the settings that a game starts with |
| `vic20_memory.*` | how much memory a VIC-20 program needs |

See [`docs/game-shelf.md`](../../../docs/game-shelf.md). Tests: `shelf_tests.cpp` in `tests/unit/host`.
