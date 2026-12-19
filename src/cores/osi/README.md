<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Ohio Scientific Superboard II / Challenger 1P / Compukit UK101 core

Core id `osi` (see [`docs/osi.md`](../../../docs/osi.md) and the worker's [progress log](../../../docs/osi-progress.md)).

| File | What it holds |
|---|---|
| `osi.cpp/.h` | The core: models, 6502 bus and memory map, keyboard matrix latch, MC6850 ACIA and cassette timers, sound (Superboard II DAC, Challenger 1P 630 tone generator), video wiring, media, services, savestates and factory. |
| `firmware.h` | The declared firmware chips (MAME's `sb2m600b` and `uk101` sets) and their SHA-1s. |
| `keyboard.cpp/.h` | The 8 x 8 keyboard matrix with the machines' legends, the five-row on-screen keyboard and `default_bindings()`. |
| `cassette.cpp/.h` | The 4800 Hz Kansas City modulator / 40 kHz tape-input sampler, the `.lod` text tape format, the recorded-tape decoder and the WAV writer. |
| `video.cpp/.h` | The 512 x 256 character display (32 x 32, 32 x 32 wide or 64 x 16; colour RAM) shown through the shared `CrtMonitor` with a blank border. |
| `tests/osi_tests.cpp` | The Catch2 tests (`[osi]`), with local-firmware and local-media cases skipping when absent. |

The shared 6502, MC6850, tape deck/formats, `StereoSynth` and `CrtMonitor` are used unchanged. The core was written
from MAME's `src/mame/osi/osi.cpp`, `osi.h` and `osi_v.cpp` (BSD-3-Clause); see `THIRD-PARTY-NOTICES.md` and
`licenses/MAME-osi-BSD-3-Clause.txt`.
