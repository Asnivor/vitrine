<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Neo Geo CD

| File | What it is |
|---|---|
| `neogeocd.cpp` | the console: both processors' maps, the window to the RAMs, the DMA, the interrupts, the watchdog |
| `drive.*` | the CD drive with its processor: commands and answers in nibbles |

The video chip is `devices/video/snk_lspc`, the sound chip `devices/sound/ym2610`, the disc's decoder `devices/storage/optical/lc8951`, all three shared.
How it works, where it comes from and what is open is in [`docs/neogeocd.md`](../../../docs/neogeocd.md). `tests/` has `[neogeocd]`, partly with real
discs, which are local.
