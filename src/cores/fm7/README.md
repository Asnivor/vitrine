<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Fujitsu FM-7 and FM-77AV

The FM-7 core covers FM-7, FM-77, FM-77AV and FM-77AV40 variants. See
[`docs/fm7.md`](../../../docs/fm7.md) for machines, settings, firmware, media, hardware, tests and limitations.

## Where it comes from

`fm7.cpp`, `keyboard.cpp` and `video.cpp` derive behaviour from MAME's Fujitsu FM-7 sources. Their headers carry
BSD-3-Clause upstream notices and Vitrine GPL-3.0-or-later modification lines. MAME's FM-7 row is in
`THIRD-PARTY-NOTICES.md`. The remaining files are Vitrine's own.

| File | What it holds |
|---|---|
| `fm7.cpp/.h` | Core, model, memory, I/O and media implementation. |
| `keyboard.cpp/.h` | FM keyboard matrix and on-screen controls. |
| `video.cpp/.h` | FM-7/77AV video page, attribute and display state. |
| `tests/` | Catch2 boot, firmware, disk/tape and determinism tests. |

The core uses M6809, AY-3-8910, YM2203, the one-bit beeper and synth, D88/disk devices, Wd1772 (as a WD1793), tape deck and
CRT monitor components from `src/devices/`.
