<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# States and saved games

What is written to disk of a machine's state.

| File | What it is |
|---|---|
| `savestate_file.*` | savestate files: a zip laid out like BizHawk's .State |
| `codec.*` | zstd, which packs states |
| `save_ram_file.*` | saved games (batteries, memory cards), written soon after a game has saved. An older one is kept beside it before a state writes over it |

Tests: `savestate_tests.cpp` and `save_ram_file_tests.cpp` in `tests/unit/host`.
