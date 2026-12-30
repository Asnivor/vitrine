<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Robotron KC 85

The KC 85 core covers KC 85/2, 85/3, 85/4 and 85/5 machines and their expansion modules. See
[`docs/kc85.md`](../../../docs/kc85.md) for models, settings, firmware, media, hardware, tests and open items.

## Where it comes from

The KC 85 driver and keyboard/video files derive MAME's Robotron driver and are GPL-2.0-or-later, while
`modules.cpp` derives module behaviour from MAME's BSD-3-Clause KC bus code. The source headers and the
corresponding `THIRD-PARTY-NOTICES.md` rows preserve those licences. Firmware declarations and remaining
top-level code are Vitrine's own.

| File | What it holds |
|---|---|
| `kc85.cpp/.h` | Core factory, models, Z80 machine state, bank switching and services. |
| `d004.cpp/.h` | The D004 floppy unit: its own Z80, memory, counter, uPD765 and two drives. Wiring after MAME's `d004.cpp`. |
| `firmware.cpp/.h` | CAOS and model firmware declarations. |
| `keyboard.cpp/.h` | MAME-derived KC keyboard matrix and U807 pulse protocol. |
| `modules.cpp/.h` | KC expansion module definitions and MAME-derived module bus behaviour. |
| `video.cpp/.h` | IRM video modes, palettes and raster rendering state. |
| `tests/` | Catch2 boot, media, module and determinism tests. |

The core uses Z80, Z80 PIO/CTC, tape deck/KC cassette formats, the uPD765 and
the floppy drives, and the band-limited synth from `src/devices/`.
