<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sharp MZ-2500

The MZ-2500 core covers the MZ-2500 and MZ-2520. See [`docs/mz.md`](../../../docs/mz.md) for Sharp MZ
models, settings, media, firmware, tests and open items.

## Where it comes from

The MZ-2500 files derive MAME's MZ-2500 driver and RP5C15 clock data. Their BSD-3-Clause headers and the
MAME MZ-2500 notice in `THIRD-PARTY-NOTICES.md` preserve upstream copyright and mark Vitrine modifications
under GPL-3.0-or-later. Vitrine's keyboard wrapper and remaining files name no origin.

| File | What it holds |
|---|---|
| `mz2500.cpp/.h` | Core, memory/bank map, I/O, clocks and media/services. |
| `keyboard.cpp/.h` | MZ-2500 keyboard matrix and on-screen controls. |
| `video.cpp/.h` | MAME-derived text, PCG and graphics drawing. |
| `tests/` | Catch2 boot, disk/tape and determinism tests. |

The core uses Z80, i8253, 8255 PPI, Z80 PIO, RP5C15, YM2203, tape/deck formats, Wd1772 (as a WD1793) disk controllers,
floppy media/formats and the beeper/synth from `src/devices/`.
