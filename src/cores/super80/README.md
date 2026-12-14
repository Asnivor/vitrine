# The Dick Smith Super-80 core

The Dick Smith Super-80 range (core id `super80`, see [`docs/super80.md`](../../../docs/super80.md)).

| File | What it holds |
|---|---|
| `super80.cpp/.h` | The core: the six models, the Z80 bus and memory map, ports &F0-&F2, the PIO keyboard, the video DMA and 6845 displays, palettes, speaker and cassette sampler, loader acceleration, media, services and factory. |
| `keyboard.cpp/.h` | The 8 x 8 keyboard matrix with the machine's legends, and the five-row on-screen keyboard. |
| `quickload.cpp/.h` | The Super-80 quickload image (the TOSEC `.ql` files): header, name, last address and the memory image at &0000. |
| `tests/super80_tests.cpp` | The Catch2 tests (`[super80]`), with local-firmware and local-media cases skipping when absent. |

The shared Z80, Z80 PIO (extended with `port_b_write` for its bit-control input match), 6845, tape deck, tape formats and
StereoSynth are used unchanged. The core was written from MAME's `super80.cpp`/`super80_m.cpp`/`super80_v.cpp` and the
Super-80's BASIC and monitor ROMs; see `THIRD-PARTY-NOTICES.md`, `licenses/MAME-super80-BSD-3-Clause.txt` and
`docs/super80.md`.
