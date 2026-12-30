# ZX Spectrum Next

The machine: [docs/specnext.md](../../../docs/specnext.md).

| File | What | From |
|---|---|---|
| `specnext.cpp` | The machine: registers, ports, clock, interrupts, NMIs, the card's ports and its ROMs, `.nex` programs | MAME `specnext.cpp`, `specnext_dma.cpp`, `specnext_im2.cpp`, `specnext_ctc.cpp`, `snapshot_nex.cpp` for what each register and port does; the time keeping is Vitrine's |
| `memory.*` | 2 MB, the MMU, the paging ports, Layer 2's windows, what goes over the lowest 16K | MAME `specnext.cpp` (`bank_update`, `memory_change`) |
| `divmmc.h` | divMMC: port &E3 and its automatic entry | MAME `specnext_divmmc.*` |
| `multiface.h` | The Multiface's button and ports | MAME `specnext_multiface.*` |
| `video.*` | The ULA and its modes, LoRes, the tilemap, Layer 2, mixing | MAME `specnext.cpp`, `specnext_layer2.cpp`, `specnext_lores.cpp`, `specnext_tiles.cpp`, `screen_ula.cpp`; drawn by stretches of a line, not by whole pictures |
| `sprites.*` | 128 sprites and their anchors | MAME `specnext_sprites.*` |
| `copper.h` | The copper | MAME `specnext_copper.cpp` |
| `timing.h` | The shapes of the frames | MAME `specnext.cpp` |
| `palette.h`, `keyboard.*` | Eight palettes; 58 keys | Vitrine's own |

MAME's sources are BSD-3-Clause, by Andrei I. Holub (`licenses/MAME-specnext-BSD-3-Clause.txt`).

From `src/devices`: the Z80 with the Z80N's instructions, the Z80 DMA with the Next's additions, the Z80 CTC, three
AY-3-8910/YM2149, two stereo DACs, the beeper, the SD card and the `.nex` reader.

`file_calls.*` and `program_card.*` (a program's files, without NextZXOS) are our own, from the system's published
description of its calls.

## What to know before changing it

- The clock counts 28 MHz. A cycle of the CPU is `step_` of them: 8, 4, 2 or 1.
- The picture reads its registers straight from the machine's array, so whatever changes one of them calls
  `Video::run_until()` first.
- `schedule()` finds the next event. Call it after anything that moves one: a line interrupt, the copper, a timer.
