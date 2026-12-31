<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Compis

TeleNova's computer for Swedish schools of 1985, and the Compis II. What it does, how it was checked and what is open is in
[`docs/compis.md`](../../../docs/compis.md).

| File | Contents |
|---|---|
| `compis.h/.cpp` | The machine: memory map, ports, cassette, disks, interrupts, media, settings and the factory |
| `video.h/.cpp` | The two graphics boards: the uPD7220, its bitmap and the picture |
| `keyboard.h/.cpp` | The keyboard, with its own 8748 |
| `tests/` | `[compis]`; most need the firmware and local disks |

The ports, the graphics boards and the keyboard are ported from MAME's `compis` driver (BSD-3-Clause).
