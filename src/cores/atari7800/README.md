<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari 7800

| File | What |
|---|---|
| `atari7800.cpp` | the console: map, clock, controllers, the mode in which it is a 2600, the models, the settings |
| `cartridge.h/.cpp` | the 7800 cartridges' boards, and the table of games that need another than their size tells |
| `palettes.h` | the 256 colours, American and European, worked out as the comment there says |

The picture chip is `devices/video/maria`. The TIA, the 2600's cartridges and the controllers are those of the `atari2600` core. What it does, how it was
checked and what is open is in [`docs/atari7800.md`](../../../docs/atari7800.md). `tests/` has `[atari7800]`, with real cartridges, which are local.
