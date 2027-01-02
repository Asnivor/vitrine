<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Super Nintendo

| File | What it is |
|---|---|
| `snes.cpp` | the console: the map, the frame, the light guns' beam, saving |
| `cartridge.*` | the cartridge's memories and their places in the map |
| `boards.*` | the chips that some cartridges have |
| `msu1.*` | the MSU-1, and the medium made of a game and its files |
| `header.*` | what a ROM's header says: map, chip, RAM, region |
| `controllers.*` | what can be plugged into the two ports |

The processor chip is `devices/soc/s_cpu`, the picture `devices/video/snes_ppu`, the sound unit `devices/soc/snes_sound`. What it does, how it was
checked and what is open is in [`docs/snes.md`](../../../docs/snes.md). `tests/` has `[snes]`, partly with real cartridges, which are local.
