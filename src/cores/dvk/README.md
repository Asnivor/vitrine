<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# DVK

The DVK-1, DVK-2 and DVK-3, Soviet desk computers of cards on a PDP-11's bus. What they do, how it was checked and what is open is in
[`docs/dvk.md`](../../../docs/dvk.md).

| File | Contents |
|---|---|
| `dvk.h/.cpp` | The DVK-3 and the factory for all: the processor's two address spaces, the registers, interrupts, media and settings |
| `dvk1.h/.cpp` | The DVK-1 and DVK-2, with the 1801VM1's board |
| `roms.h/.cpp` | The models' and the firmware's names |
| `ie15.h/.cpp` | The 15IE-00-013, the terminal of those two |
| `ie15_keyboard.h/.cpp` | Its keyboard |
| `terminal.h/.cpp` | The KSM, the terminal on a card: its 8080, its lines and its picture |
| `keyboard.h/.cpp` | The MS 7004 and the codes it sends |
| `console.h/.cpp` | The processor board's serial line to the terminal |
| `graphics.h/.cpp` | The KGD, 400 by 286 dots over the text |
| `disks.h/.cpp` | The KMD and the RX01, each with its two drives |
| `tests/` | `[dvk]`; those marked `[local]` need the firmware and a disk |

The processors are `src/devices/cpu/k1801vm1/` and `k1801vm2/`, the terminal's `src/devices/cpu/ie15/`, the disk controllers
`src/devices/storage/floppy/controllers/kmd/` and `rx01/`.
