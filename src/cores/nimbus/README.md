<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# RM Nimbus

Research Machines' computer for British schools of 1985, the PC-186. What it does, how it was checked and what is open is in
[`docs/nimbus.md`](../../../docs/nimbus.md).

| File | Contents |
|---|---|
| `nimbus.h/.cpp` | The machine: memory map, ports, interrupts, sound, mouse, settings and the factory |
| `video.h/.cpp` | The video gate array: its registers, the bitmap and the picture |
| `peripheral_controller.h/.cpp` | The 8031 with its settings memory, keyboard and mouse lines |
| `storage.h/.cpp` | The WD2793 with two drives, and the SCSI hard disk |
| `keyboard.h/.cpp` | The keyboard: keys, legends and rows |
| `tests/` | `[nimbus]`; most need the firmware and local disks |

The ports, the video gate array and the 8031's wiring are ported from MAME's `rmnimbus` driver (BSD-3-Clause).
