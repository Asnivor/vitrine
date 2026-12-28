<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Neo Geo

| File | What it is |
|---|---|
| `neogeo.cpp` | the console: both processors' maps, the switches, the controllers, the memory card |
| `cartridge.*` | what the cartridges' boards do: banks, and the chips that answer questions |
| `rom_set.*` | the `.neo` file, and how one is made from the ROMs of a set |
| `decryption.*`, `cmc_tables.h` | the later cartridges' ROMs put right |

The video chip is `devices/video/snk_lspc`, the sound chip `devices/sound/ym2610`. What it does, how it was checked and what is open is in
[`docs/neogeo.md`](../../../docs/neogeo.md). `tests/` has `[neogeo]`, partly with real cartridges, which are local.
