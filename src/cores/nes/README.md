<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Famicom and NES

| File | What |
|---|---|
| `nes.cpp` | the consoles: map, the order of processor and picture within a cycle, DMA, light gun, mixing, the models, the settings |
| `image.h/.cpp` | iNES and NES 2.0 files |
| `cartridge.h/.cpp` | a cartridge: its memories, how banks are set, the counters, the sound chips, the state |
| `boards_nintendo.cpp` | MMC1, MMC2, MMC4, MMC5 |
| `boards_mmc3.cpp` | MMC3 and what was made after it, Namco's 108, Tengen's RAMBO-1 |
| `boards_konami.cpp` | VRC1 to VRC7 |
| `boards_makers.cpp` | Bandai, Irem, Jaleco, Namco, Sunsoft, Taito, NTDEC |
| `boards_latches.cpp` | boards without a chip of their own, and collections of games |
| `controllers.h/.cpp` | pads, four-player adapters, Zapper, paddle, Power Pad, and what the Famicom's expansion port takes |
| `wanted_controllers.h/.cpp` | which games want which of them |
| `colours.h` | the colours, made by `tools/generators/nes_colours.py` |

A new board needs its number in `kKnown` (`cartridge.cpp`), its writes in a `write_` function and its banks in the `map_` one beside it. The banks must
follow from the registers alone: they aren't in the state.

What some boards' registers do comes from MAME (BSD-3-Clause), see `THIRD-PARTY-NOTICES.md`. What it does, how it was checked and what is open is in
[`docs/nes.md`](../../../docs/nes.md). `tests/` has `[nes]`; the ones with real cartridges need local files.
