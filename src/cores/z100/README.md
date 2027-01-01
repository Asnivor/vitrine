# Zenith Z-100 (Heathkit H-100)

The machine of two processors of 1982. What it does, how it was checked and what is open is in
[`docs/z100.md`](../../../docs/z100.md).

| File | Contents |
|---|---|
| `z100.h/.cpp` | The machine: both processors, memory, ports, interrupts, disks, printers, settings and the factory |
| `video.h/.cpp` | The video board: three planes behind a mapping PROM, and the 6845 |
| `keyboard.h/.cpp` | The keyboard, its 8041A and the beeper |
| `tests/` | `[z100]`; they need the firmware and local disks |

Ported from MAME's driver by Angelo Salese and AJR (BSD-3-Clause).
