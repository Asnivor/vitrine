<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# DVK

The DVK-3, a Soviet desk computer of cards on a PDP-11's bus. What it does, how it was checked and what is open is in
[`docs/dvk.md`](../../../docs/dvk.md).

| File | Contents |
|---|---|
| `dvk.h/.cpp` | The machine: the processor's two address spaces, the registers, interrupts, media, settings and the factory |
| `terminal.h/.cpp` | The KSM, the terminal on a card: its 8080, its lines and its picture |
| `keyboard.h/.cpp` | The MS 7004 and the codes it sends |
| `console.h/.cpp` | The processor board's serial line to the terminal |
| `graphics.h/.cpp` | The KGD, 400 by 286 dots over the text |
| `disks.h/.cpp` | The KMD with its two drives |
| `tests/` | `[dvk]`; those marked `[local]` need the firmware and a disk |

The processor is `src/devices/cpu/k1801vm2/`, the disk controller `src/devices/storage/floppy/controllers/kmd/`.
