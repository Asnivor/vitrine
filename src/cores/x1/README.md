<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sharp X1

The X1 core covers Sharp X1 machines and their 2D disk and cassette media. See
[`docs/x1.md`](../../../docs/x1.md) for models, settings, firmware, hardware, media, tests and limitations.

## Where it comes from

MAME supplies the X1 memory/I/O map, sub-CPU, video and tape format behaviour. The relevant MAME and MAME format
rows are LGPL-2.1-or-later or BSD-3-Clause in `THIRD-PARTY-NOTICES.md`, with Vitrine modification headers under
GPL-3.0-or-later. The core's remaining declarations and wrappers name no origin.

| File | What it holds |
|---|---|
| `x1.cpp/.h` | Core factory, Z80 machine state, memory/I/O, disk/tape and services. |
| `sub_cpu.cpp/.h` | MAME-derived keyboard/sub-I/O CPU state and keyboard tables. |
| `video.cpp/.h` | MAME-derived PCG addressing and display mixing. |
| `cassette.cpp/.h` | MAME-derived X1 tape packed-sample handling. |
| `tests/` | Catch2 boot, disk/tape and determinism tests. |

The core uses Z80, 8255 PPI, Z80 CTC/DMA/SIO, AY-3-8910, WD1793, floppy media/formats, tape deck/formats and
CRT monitor devices from `src/devices/`.

The display is a cosmetic setting: the turbo's dual-scan one, which blanks for 800 ms while it switches between
15.72 and 24.96 kHz, or a 15 kHz monitor, which shows nothing of the 24 kHz modes (`devices/video/multisync_monitor`).
