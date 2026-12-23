# Apricot

ACT's Apricot PC of 1983: an 8086 with an 8089 beside it, running MS-DOS but not IBM's machine. What it does, how it was
checked and what is open is in [`docs/apricot.md`](../../../docs/apricot.md).

| File | Contents |
|---|---|
| `apricot.h/.cpp` | The machine: memory, ports, interrupts, sound, disks, settings and the factory |
| `keyboard.h/.cpp` | The keyboard, which is a serial device with the clock and the mouse in it |
| `winchester.h/.cpp` | The Xi's hard disk board |
| `tests/` | `[apricot]`; they need the firmware and local disks |

The display is `cores/shared/cell_video.h`, the 8089 `devices/cpu/i8089`. Ported from MAME's driver by Dirk Best
(GPL-2.0-or-later).
