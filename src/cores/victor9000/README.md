# Victor 9000 (Sirius 1)

Chuck Peddle's 8088 machine of 1982. What it does, how it was checked and what is open is in
[`docs/victor9000.md`](../../../docs/victor9000.md).

| File | Contents |
|---|---|
| `victor9000.h/.cpp` | The machine: memory, interrupts, sound, brightness, settings and the factory |
| `floppy.h/.cpp` | The disk controller: the GCR logic, three 6522s, the steppers and the 8048 that sets the speeds |
| `drive_slot.h/.cpp` | A drive's door |
| `keyboard.h/.cpp` | The keyboard and its 8021 |
| `tests/` | `[victor9000]`; they need the firmware and local disks |

The display is `cores/shared/cell_video.h`. Ported from MAME's driver by Curt Coder (BSD-3-Clause).
