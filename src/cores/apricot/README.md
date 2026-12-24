# Apricot

ACT's Apricot PC of 1983 and Xi, an 8086 with an 8089 beside it, and the F1, F2 and Portable of 1984. They run MS-DOS
but aren't IBM's machine. What it does, how it was checked and what is open is in
[`docs/apricot.md`](../../../docs/apricot.md).

| File | Contents |
|---|---|
| `apricot.h/.cpp` | The machine: memory, ports, interrupts, sound, disks, settings and the factory |
| `keyboard.h/.cpp` | The keyboard, which is a serial device with the clock and the mouse in it |
| `f1.h/.cpp` | The F1 and F2: another machine, with a colour display and Zilog's chips |
| `f1_keyboard.h/.cpp` | Their infra-red keyboard, and the Portable's |
| `portable.h/.cpp` | The Portable: another machine again, with a flat display and Intel's chips |
| `winchester.h/.cpp` | The Xi's hard disk board |
| `tests/` | `[apricot]`; they need the firmware and local disks |

The display is `cores/shared/cell_video.h`, the 8089 `devices/cpu/i8089`. Ported from MAME's driver by Dirk Best
(GPL-2.0-or-later).
