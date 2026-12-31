# The Dick Smith Super-80 core

The Dick Smith Super-80 range (core id `super80`, see [`docs/super80.md`](../../../docs/super80.md)).

| File | What it holds |
|---|---|
| `super80.cpp/.h` | The core: the six models, the Z80 bus and memory map, ports &F0-&F2, the PIO keyboard, the video DMA and 6845 displays, palettes, speaker and cassette sampler, loader acceleration, media, services and factory. |
| `keyboard.cpp/.h` | The 8 x 8 keyboard matrix with the machine's legends, and the five-row on-screen keyboard. |
| `disks.cpp/.h` | The R's and V's disk board: the WD2793, the Z80 DMA, the signals and the drive latch, with two drives by default and an optional C and D pair. |
| `start_disk.asm/.h` | The starter that the Start Disk button puts at &0000, and its bytes (`tools/testrom/asm.py`). |
| `tests/super80_tests.cpp` | The Catch2 tests (`[super80]`), with local-firmware and local-media cases skipping when absent. |

The shared Z80, Z80 PIO (extended with `port_b_write` for its bit-control input match), 6845, tape deck, tape formats and
StereoSynth are used unchanged. The core was written from MAME's `super80.cpp`/`super80_m.cpp`/`super80_v.cpp` and the
Super-80's BASIC and monitor ROMs; see `THIRD-PARTY-NOTICES.md`, `licenses/MAME-super80-BSD-3-Clause.txt` and
`docs/super80.md`.
