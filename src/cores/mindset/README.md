<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Mindset

Mindset Corporation's graphics computer of 1984. What it does, how it was checked and what is open is in
[`docs/mindset.md`](../../../docs/mindset.md).

| File | Contents |
|---|---|
| `mindset.h/.cpp` | The machine: memory map, watched ports, interrupts, sound, media, settings and the factory |
| `display.h/.cpp` | The display processor: modes, palette and the picture |
| `coprocessor.h/.cpp` | The graphics coprocessor: blits, fills, lines and text |
| `keyboard.h/.cpp` | The keyboard: keys, legends and rows |
| `tests/` | `[mindset]`; most need the firmware and local disks |

The display, the coprocessor and the watched ports are ported from MAME's `mindset` driver (BSD-3-Clause).
